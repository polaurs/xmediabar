# One version for the resources, the XTS About page, the updater and MSI.
. "$PSScriptRoot/Update-Signing.ps1"
function Write-XmbConfig([string]$Version,[string]$UpdateBase,[string]$Path) {
    if ($Version -cnotmatch '^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,4})(-(dev|beta))?$') {
        throw 'Version must be major.minor.patch with optional -dev or -beta'
    }
    $v=[version]$Version.Split('-')[0]
    if($v.Major -gt 255 -or $v.Minor -gt 255 -or $v.Build -gt 65535){throw 'Unsupported Windows Installer version'}
    $domain=''
    $folder=''
    $github = [int]($UpdateBase -ceq 'github')
    if($github) {
        $domain='api.github.com'
    } elseif($UpdateBase) {
        if ($UpdateBase.Length -gt 480 -or $UpdateBase -cnotmatch '^https://([A-Za-z0-9][A-Za-z0-9.-]*[A-Za-z0-9])((?:/[A-Za-z0-9][A-Za-z0-9._~-]*)*)/?$') {
            throw 'UpdateBase requires an HTTPS host and optional simple directory, without user information, query, port or fragment.'
        }
        $domain=$Matches[1].ToLowerInvariant()
        $folder=$Matches[2]
        if($domain.Contains('..') -or [uri]::CheckHostName($domain) -ne [System.UriHostNameType]::Dns){throw 'Invalid publisher host'}
    }
    # The public pin is a build input. Never consult a downloaded key or a
    # user preference when authenticating an update.
    $publicKey = (Get-XmbUpdatePublicKey) -join ','
    $info=@(
        "#define XMB_UPDATE_PUBLIC_KEY {$publicKey}"
        "#define XMB_GITHUB_RELEASES $github"
        "#define XMB_VERSION_WORDS $($v.Major),$($v.Minor),$($v.Build),0"
        "#define XMB_VERSION_STRING `"$Version\0`""
        "#define XMB_VERSION L`"$Version`""
        "#define XMB_RELEASE_HOST L`"$domain`""
        "#define XMB_RELEASE_PREFIX L`"$folder`""
    ) -join "`n"
    $info+="`n"
    if(!(Test-Path -LiteralPath $Path) -or [IO.File]::ReadAllText($Path) -cne $info) {
        [IO.File]::WriteAllText($Path,$info,[Text.Encoding]::ASCII)
    }
}
