#requires -Version 7.2
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/../tools/Build-Cache.ps1"
$source = (New-TemporaryFile).FullName
$first = (New-TemporaryFile).FullName
$second = (New-TemporaryFile).FullName
$stamp = "$first.sha256"
$outputs = @($first,$second)
$produce = {
    [IO.File]::WriteAllText($first,'one')
    [IO.File]::WriteAllText($second,'two')
}
try {
    [IO.File]::WriteAllText($source,'first')
    $key = Get-XmbBuildKey @($source) @('release','SDK1')
    Invoke-XmbBuildStep $key $outputs $produce
    Invoke-XmbBuildStep $key $outputs { throw 'Rebuilt unchanged inputs' }
    $date = [IO.File]::GetLastWriteTimeUtc($source)
    [IO.File]::WriteAllText($source,'other')
    [IO.File]::SetLastWriteTimeUtc($source, $date)
    $changed = Get-XmbBuildKey @($source) @('release','SDK1')
    if (Test-XmbBuildOutput $changed $outputs) { throw 'Ignored equal-size, same-time content edit' }
    Invoke-XmbBuildStep $changed $outputs $produce
    $debugKey = Get-XmbBuildKey @($source) @('debug','SDK1')
    if (Test-XmbBuildOutput $debugKey $outputs) { throw 'Ignored flags change' }
    [IO.File]::WriteAllText($second,'bad')
    if (Test-XmbBuildOutput $changed $outputs) { throw 'Accepted damaged secondary output' }
    Invoke-XmbBuildStep $changed $outputs $produce
    [IO.File]::Delete($first)
    if (Test-XmbBuildOutput $changed $outputs) { throw 'Accepted missing primary output' }
    Invoke-XmbBuildStep $changed $outputs $produce
    [IO.File]::WriteAllText($stamp,'truncated')
    if (Test-XmbBuildOutput $changed $outputs) { throw 'Accepted damaged stamp' }
    Invoke-XmbBuildStep $changed $outputs $produce
    try {
        Invoke-XmbBuildStep $changed $outputs { [IO.File]::WriteAllText($first,'partial'); throw 'Simulated failure' } -Force
        throw 'Tool error swallowed'
    } catch {
        if ($_.Exception.Message -ne 'Simulated failure') { throw }
    }
    if (Test-XmbBuildOutput $changed $outputs) { throw 'Reused failed build' }
    Write-Host 'Build cache input, output, failure and rebuild checks passed.'
} finally {
    foreach ($path in $source,$first,$second,$stamp) { [IO.File]::Delete($path) }
}
