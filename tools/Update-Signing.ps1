#requires -Version 7.2
# Only the public CNG ECC blob belongs in the source tree. The update signing
# identity is independent of the app's settings, updater downloads and TLS.
function Get-XmbUpdateKeyFile {
    $local = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
    if (!$IsWindows -or !$local) { throw 'Update signing requires a Windows user profile.' }
    Join-Path $local 'XMediaBar-Release/signing/windows-p256.dpapi'
}

function Get-XmbUpdatePublicKey {
    $pin = Join-Path $PSScriptRoot '../resources/update-p256.pub'
    $bytes = [Convert]::FromBase64String([IO.File]::ReadAllText($pin).Trim())
    if ($bytes.Length -ne 72 -or [Convert]::ToHexString($bytes,0,8) -cne '4543533120000000') {
        throw 'Expected an ECDSA P-256 CNG public key.'
    }
    $key = [Security.Cryptography.CngKey]::Import($bytes,[Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $key.Dispose()
    return ,$bytes
}

function New-XmbUpdateIdentity {
    $file = Get-XmbUpdateKeyFile
    $pin = Join-Path $PSScriptRoot '../resources/update-p256.pub'
    if ([IO.File]::Exists($pin) -or [IO.File]::Exists($file)) {
        throw 'An update identity already exists. Never replace the pinned key on a live channel.'
    }
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
    $signer = [Security.Cryptography.ECDsaCng]::new(256)
    $secret = $null
    try {
        $public = $signer.Key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
        $secret = $signer.Key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
        $protected = [Security.Cryptography.ProtectedData]::Protect($secret,$public,
            [Security.Cryptography.DataProtectionScope]::CurrentUser)
        $stream = [IO.File]::Open($file,'CreateNew','Write','None')
        try { $stream.Write($protected,0,$protected.Length) } finally { $stream.Dispose() }
        $stream = [IO.File]::Open($pin,'CreateNew','Write','None')
        try {
            $encoded = [Text.Encoding]::ASCII.GetBytes([Convert]::ToBase64String($public) + "`n")
            $stream.Write($encoded,0,$encoded.Length)
        } finally { $stream.Dispose() }
    } finally {
        if ($secret) { [Array]::Clear($secret,0,$secret.Length) }
        $signer.Dispose()
    }
    Write-Host 'Created the XMediaBar update identity for the current Windows user.'
}

function Test-XmbUpdateSignature([byte[]]$Document,[byte[]]$Signature) {
    if (!$Document.Length -or $Document.Length -gt 32768 -or $Signature.Length -ne 64) { return $false }
    $key = [Security.Cryptography.CngKey]::Import((Get-XmbUpdatePublicKey),[Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    try {
        $verifier = [Security.Cryptography.ECDsaCng]::new($key)
        try {
            return $verifier.VerifyData($Document,$Signature,[Security.Cryptography.HashAlgorithmName]::SHA256,
                [Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation)
        } finally { $verifier.Dispose() }
    } finally { $key.Dispose() }
}

function New-XmbUpdateSignature([byte[]]$Document) {
    $file = Get-XmbUpdateKeyFile
    if (![IO.File]::Exists($file)) { throw 'The XMediaBar publisher key is unavailable. Use build.ps1 test for local builds.' }
    $public = Get-XmbUpdatePublicKey
    $secret = $null
    try {
        $secret = [Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($file),$public,
            [Security.Cryptography.DataProtectionScope]::CurrentUser)
        $key = [Security.Cryptography.CngKey]::Import($secret,[Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
        try {
            if ([Convert]::ToBase64String($key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)) -cne
                [Convert]::ToBase64String($public)) { throw 'Wrong publisher key.' }
            $signer = [Security.Cryptography.ECDsaCng]::new($key)
            try {
                $signature = $signer.SignData($Document,[Security.Cryptography.HashAlgorithmName]::SHA256,
                    [Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation)
            } finally { $signer.Dispose() }
        } finally { $key.Dispose() }
    } finally {
        if ($secret) { [Array]::Clear($secret,0,$secret.Length) }
    }
    if (!(Test-XmbUpdateSignature $Document $signature)) { throw 'New update signature failed verification.' }
    return ,$signature
}
