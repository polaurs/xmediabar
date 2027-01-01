# A non-persistent, silent WASAPI child. Never uses system loopback.
param([switch]$Run)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    [void][IO.Directory]::CreateDirectory((Join-Path $pwd 'build/audio-fixture'))
    Invoke-XmbTool $tc.Cl ($flags+@('/MP4','/Fo:build/audio-fixture/','tests/audio_session.cpp','src/native/common.cpp',
        'src/native/audio.cpp','src/native/spectrum.cpp','/Fe:build/XmbAudioFixture.exe','/link')+$libs)
    if ($Run) {Invoke-XmbTool './build/XmbAudioFixture.exe' @('--own-session')}
} finally {Pop-Location}
