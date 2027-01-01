# Content keys cover project inputs, build settings and the outputs actually reused.
# A missing, partial or stale stamp is a miss. Only successful tools publish stamps.
function Get-XmbBuildKey([string[]]$Files, [string[]]$Options) {
    $parts = [Collections.Generic.List[string]]::new()
    foreach ($option in $Options) { $parts.Add($option) }
    foreach ($file in $Files) {
        $path = [IO.Path]::GetFullPath($file, $pwd.Path)
        $parts.Add($path)
        $parts.Add([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([IO.File]::ReadAllBytes($path))))
    }
    $bytes = [Text.Encoding]::UTF8.GetBytes([string]::Join([char]0, $parts.ToArray()))
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
}

function Test-XmbBuildOutput([string]$Key, [string[]]$Outputs) {
    $stamp = [IO.Path]::GetFullPath($Outputs[0] + '.sha256', $pwd.Path)
    if (![IO.File]::Exists($stamp)) { return $false }
    foreach ($output in $Outputs) {
        if (![IO.File]::Exists([IO.Path]::GetFullPath($output, $pwd.Path))) { return $false }
    }
    [IO.File]::ReadAllText($stamp) -ceq (Get-XmbBuildKey $Outputs @($Key))
}

function Save-XmbBuildOutput([string]$Key, [string[]]$Outputs) {
    $stamp = [IO.Path]::GetFullPath($Outputs[0] + '.sha256', $pwd.Path)
    [IO.File]::WriteAllText($stamp, (Get-XmbBuildKey $Outputs @($Key)))
}

function Invoke-XmbBuildStep([string]$Key, [string[]]$Outputs, [scriptblock]$Execute, [switch]$Force) {
    if (!$Force -and (Test-XmbBuildOutput $Key $Outputs)) {
        Write-Verbose "Reusing $($Outputs[0])"
        return
    }
    & $Execute
    Save-XmbBuildOutput $Key $Outputs
}
