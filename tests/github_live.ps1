#requires -Version 7.2
# The regular test, integration and package targets never run this network probe.
[CmdletBinding()]
param([switch]$Run,[string]$RunningVersion,[switch]$Download)
$ErrorActionPreference='Stop'
if(!$Run){throw 'Pass -Run to contact GitHub. Add -Download to check both packages without launching them.'}
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    . ./tools/Build-Config.ps1
    $tc=Get-NativeToolchain
    $dir='build/fixtures/github-live'
    [void][IO.Directory]::CreateDirectory("$pwd/$dir")
    if(!$RunningVersion){$RunningVersion=(Get-Content VERSION -Raw).Trim()}
    Write-XmbConfig $RunningVersion 'github' "$pwd/$dir/xmb_build.h"
    $flags=@("/I$dir") + (Get-XmbCompileFlags)
    $sources=@('common','http','release','github_release','update_key') | ForEach-Object { "src/native/$_.cpp" }
    Invoke-XmbTool $tc.Cl ($flags + @('/MP4',"/Fo:$dir/","/Fe:$dir/github_live.exe",'tests/github_live.cpp') +
        $sources + @('/link') + (Get-XmbSystemLibraries))
    $options=@()
    if($Download){$options+='--download'}
    Invoke-XmbTool "$dir/github_live.exe" $options
} finally { Pop-Location }
