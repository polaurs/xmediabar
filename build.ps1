#requires -Version 7.2
[CmdletBinding()]
param(
    [ValidateSet('build','test','stress','package','run','demo','probe','integration','preview-test')]
    [string]$Action = 'build',
    [string]$Compiler = 'xtsc',
    [string]$Toolchain,
    [string]$UpdateBase='',
    [switch]$Rebuild
)
$ErrorActionPreference = 'Stop'
if (!$IsWindows -or ![Environment]::Is64BitProcess) { throw 'XMediaBar requires Windows x64 and a 64-bit PowerShell.' }
Push-Location -LiteralPath $PSScriptRoot
$oldInclude = $env:INCLUDE
$oldLib = $env:LIB
try {
    . ./tools/Toolchain.ps1
    $tc = Get-NativeToolchain
    $compilerFile = Get-Item -LiteralPath (Get-Command $Compiler -CommandType Application).Source
    if ($compilerFile.LinkType) { $compilerFile = $compilerFile.ResolveLinkTarget($true) }
    if (!$Toolchain) { $Toolchain = Join-Path $compilerFile.Directory.Parent.FullName 'toolchain' }
    $libDir = Join-Path (Resolve-Path -LiteralPath $Toolchain) 'x86_64-w64-mingw32/lib'
    $dep = (Get-Content -Raw ./xts.json | ConvertFrom-Json).dependencies.xframe
    $frameRoot = (Resolve-Path -LiteralPath $dep.path).Path
    $frameVersion = (Get-Content -Raw -LiteralPath "$frameRoot/VERSION").Trim()
    if ($frameVersion -ne $dep.version) { throw "XFrame $($dep.version) required, found $frameVersion" }
    $packages = (& $compilerFile.FullName --help | Out-String).Contains('--locked')
    if ($packages) {
        Invoke-XmbTool $compilerFile.FullName @('lock','--check')
        $entry = 'src/main.xts'
        Write-Host 'XTS packages: locked XFrame exports and native dependencies'
    } else {
        . ./tools/LegacyXts.ps1
        $entry = Get-XmbLegacyEntry $PSScriptRoot $frameRoot
        Write-Host 'XTS legacy compiler: relative imports generated in build/legacy-xts'
    }
    $flags = Get-XmbCompileFlags
    $libraries = Get-XmbSystemLibraries
    $version = (Get-Content -Raw ./VERSION).Trim()
    Write-Host "XMediaBar $version / XFrame $frameVersion / MSVC $($tc.Tools) / Windows SDK $($tc.Sdk)"
    [void][IO.Directory]::CreateDirectory("$PSScriptRoot/build/obj")
    . ./tools/Build-Config.ps1
    Write-XmbConfig $version $UpdateBase "$pwd/build/xmb_build.h"
    $buildKey = "$($tc.Tools) $($tc.Sdk) $flags $version $UpdateBase".Trim()
    $keyFile = 'build/obj/toolchain.txt'
    $force = $Rebuild -or !(Test-Path $keyFile) -or (Get-Content $keyFile -Raw).Trim() -ne $buildKey
    $latestHeader = (Get-ChildItem -Path src/native/*.hpp,tools/Toolchain.ps1 | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1).LastWriteTimeUtc
    $native = Get-ChildItem -Path src/native/*.cpp
    $objects = @()
    $pending = @()
    foreach ($source in $native) {
        $object = "build/obj/$($source.BaseName).obj"
        $objects += $object
        if ($force -or !(Test-Path $object) -or (Get-Item $object).LastWriteTimeUtc -lt $latestHeader -or
            (Get-Item $object).LastWriteTimeUtc -lt $source.LastWriteTimeUtc) {
            $pending += $source.FullName
        }
    }
    if ($pending.Count) {
        Invoke-XmbTool $tc.Cl ($flags + @('/c','/MP4','/Fo:build\obj\') + $pending)
        Set-Content -LiteralPath $keyFile -Value $buildKey -Encoding utf8NoBOM
    }
    $linkOptions = @('/NOLOGO','/DLL','/MACHINE:X64','/OPT:REF','/OPT:ICF','/OUT:build/xmbhost.dll','/IMPLIB:build/xmbhost.lib')
    Invoke-XmbTool $tc.Link ($linkOptions + $objects + $libraries)
    ./tools/New-Icon.ps1
    Invoke-XmbTool $tc.Rc @('/nologo','/Ibuild','/fo','build/link.res','resources/link.rc')
    Invoke-XmbTool $tc.Cl ($flags + @('src/link/main.cpp','/Fo:build/link.obj','/Fe:build/XMBLink.exe','build/link.res',
        '/link','/SUBSYSTEM:WINDOWS','shell32.lib','advapi32.lib','wtsapi32.lib'))
    Invoke-XmbTool $tc.Rc @('/nologo','/Ibuild','/fo','build/app.res','resources/app.rc')
    $convert = Join-Path (Split-Path -Parent $tc.Link) 'cvtres.exe'
    Invoke-XmbTool $convert @('/NOLOGO','/MACHINE:X64','/OUT:build/xmb_resource.obj','build/app.res')
    $xtsFlags = @($entry,'--no-cache','--release','--link','build/xmb_resource.obj','--link','build/xmbhost.lib')
    if ($packages) { $xtsFlags += '--locked' }
    else {
        $xtsFlags += @('--link', "$frameRoot/src/win/graphics.c")
        foreach ($name in 'd2d1','dwrite','gdi32') {
            $xtsFlags += @('--link', (Resolve-Path -LiteralPath "$libDir/lib$name.a").Path)
        }
    }
    $console = './build/XMediaBar.Cli.exe'
    $gui = './build/XMediaBar.exe'
    Invoke-XmbTool $compilerFile.FullName ($xtsFlags + @('-o',$console))
    Copy-Item -LiteralPath $console -Destination $gui -Force
    Invoke-XmbTool $tc.Edit @('/NOLOGO','/SUBSYSTEM:WINDOWS',$gui)
    if ($Action -in 'test','package') {
        & "$frameRoot/build.ps1" test -Compiler $compilerFile.FullName -Toolchain $Toolchain
        Invoke-XmbTool $compilerFile.FullName @('tests/timing.xts','--release','--no-alloc','--no-cache','-o','build/timing.exe')
        Invoke-XmbTool './build/timing.exe' @()
        $modules = @('common','folders','aimp','desktop','accessibility','http','image','artwork','lyrics','lyrics_sources','tag_lyrics','lyric_catalog','qq_lyrics','media','players','audio','spectrum','preferences','placement','spotify_data','oauth')
        $testObjects = @($modules | ForEach-Object { "build/obj/$_.obj" })
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/native_tests.obj','tests/native_tests.cpp','/Fe:build/native_tests.exe') + $testObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/native_tests.exe' @()
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/link_tests.obj','tests/link.cpp','/Fe:build/link_tests.exe'))
        Invoke-XmbTool './build/link_tests.exe' @()
        $mockObjects = @('build/obj/common.obj','build/obj/spotify.obj','build/obj/spotify_data.obj')
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/spotify_test.obj','tests/spotify.cpp','/Fe:build/spotify_test.exe') + $mockObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/spotify_test.exe' @()
        $spwObjects = @('common','lyrics','spw_events','spw_client') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/spw_test.obj','tests/spw.cpp','/Fe:build/spw_test.exe') + $spwObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/spw_test.exe' @()
        $catalogObjects = @('common','folders','lyrics','lyrics_sources','tag_lyrics','lyric_catalog','qq_lyrics','preferences') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/catalog_test.obj','tests/lyric_catalog.cpp','/Fe:build/catalog_test.exe') + $catalogObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/catalog_test.exe' @()
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/qq_test.obj','tests/qq_lyrics.cpp','/Fe:build/qq_test.exe') + $catalogObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/qq_test.exe' @()
        $clientObjects = @('common','folders','players','aimp','image','artwork','lyrics','lyrics_sources','tag_lyrics','lyric_catalog','qq_lyrics') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/client_protocols.obj','tests/client_protocols.cpp','/Fe:build/client_protocols.exe') + $clientObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/client_protocols.exe' @()
        $desktopObjects = @('common','aimp','desktop','accessibility','image') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/desktop_protocols.obj','tests/desktop_protocols.cpp','/Fe:build/desktop_protocols.exe') + $desktopObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/desktop_protocols.exe' @()
        ./tests/config.ps1
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/releases.obj','tests/releases.cpp','build/obj/common.obj','build/obj/release.obj','/Fe:build/releases.exe','/link') + $libraries)
        Invoke-XmbTool './build/releases.exe' @()
        Invoke-XmbTool $console @('--smoke')
        Invoke-XmbTool $console @('--exercise')
        $start = [DateTime]::UtcNow
        Invoke-XmbTool $console @('--render-all','--output','build/shots')
        ./tests/frames.ps1 -Since $start
        $startInfo = [Diagnostics.ProcessStartInfo]::new((Resolve-Path $gui).Path, '--smoke')
        $startInfo.UseShellExecute = $false
        $startInfo.CreateNoWindow = $true
        $smoke = [Diagnostics.Process]::Start($startInfo)
        try {
            if (!$smoke.WaitForExit(15000)) { throw 'GUI smoke test timed out' }
            if ($smoke.ExitCode -ne 0) { throw "GUI smoke failed ($($smoke.ExitCode))" }
        } finally { $smoke.Dispose() }
        Write-Host 'Offline tests passed.'
    }
    if ($Action -eq 'package') { ./tools/Package.ps1 -Version $version }
    if ($Action -eq 'stress') {
        Invoke-XmbTool $console @('--stress')
        Invoke-XmbTool $console @('--idle-test')
    }
    if ($Action -eq 'integration') {
        ./tests/smtc.ps1 own-session
        ./tests/session_ui.ps1 -Run
        ./tests/audio_session.ps1 -Run
        ./tests/player_ui.ps1 -Run
        ./tests/taskbar.ps1 -Run
    }
    if ($Action -eq 'preview-test') { ./tests/preview.ps1 -Run }
    if ($Action -eq 'probe') { Invoke-XmbTool $console @('--probe') }
    if ($Action -eq 'run') { & $gui }
    if ($Action -eq 'demo') { & $gui --demo }
} finally {
    $env:INCLUDE = $oldInclude
    $env:LIB = $oldLib
    Pop-Location
}
