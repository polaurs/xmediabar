#requires -Version 7.2
[CmdletBinding()]
param(
    [ValidateSet('build','test','measure','stress','package','run','demo','probe','integration','preview-test')]
    [string]$Action = 'build',
    [string]$Compiler = 'xtsc',
    [string]$Toolchain,
    [string]$UpdateBase='github',
    [switch]$Rebuild,
    [switch]$WholeProgram
)
$ErrorActionPreference = 'Stop'
if (!$IsWindows -or ![Environment]::Is64BitProcess) { throw 'XMediaBar requires Windows x64 and a 64-bit PowerShell.' }
Push-Location -LiteralPath $PSScriptRoot
$oldInclude = $env:INCLUDE
$oldLib = $env:LIB
try {
    . ./tools/Toolchain.ps1
    . ./tools/Build-Cache.ps1
    $compilerFile = Get-Item -LiteralPath (Get-Command $Compiler -CommandType Application).Source
    if ($compilerFile.LinkType) { $compilerFile = $compilerFile.ResolveLinkTarget($true) }
    if (!$Toolchain) { $Toolchain = Join-Path $compilerFile.Directory.Parent.FullName 'toolchain' }
    $dep = (Get-Content -Raw ./xts.json | ConvertFrom-Json).dependencies.xframe
    $frameRoot = (Resolve-Path -LiteralPath $dep.path).Path
    $frameVersion = (Get-Content -Raw -LiteralPath "$frameRoot/VERSION").Trim()
    if ($frameVersion -ne $dep.version) { throw "XFrame $($dep.version) required, found $frameVersion" }
    # Check the lock and v120 pointer types before changing INCLUDE/LIB for MSVC.
    # Only the application's own imports belong in the host DLL.
    [void][IO.Directory]::CreateDirectory("$PSScriptRoot/build/obj")
    $imports = 'build/host.imports.h'
    $headerFlags = @('src/host.xts','--locked','--release','--emit=import-header','--import-prefix','xmb_','-o',$imports)
    if ($Rebuild -or $Action -eq 'package') { $headerFlags += '--no-cache' }
    else { $headerFlags += @('--cache-dir','build/xts-cache') }
    $check = & $compilerFile.FullName @headerFlags
    if ($LASTEXITCODE -ne 0) {
        $report = $check | ConvertFrom-Json -ErrorAction SilentlyContinue
        if (!$report.diagnostics) { Write-Host $check }
        foreach ($d in $report.diagnostics | Select-Object -First 5) {
            Write-Host "$($d.path)($($d.line),$($d.column)) $($d.code) $($d.message)"
        }
        throw 'Cannot generate host imports. Use xtsc Windows v120 or later (ReadonlyPtr) and verify xts.lock with xtsc lock --check.'
    }
    $tc = Get-NativeToolchain
    $flags = Get-XmbCompileFlags
    $libraries = Get-XmbSystemLibraries
    $version = (Get-Content -Raw ./VERSION).Trim()
    Write-Host "XMediaBar $version / XFrame $frameVersion / MSVC $($tc.Tools) / Windows SDK $($tc.Sdk)"
    . ./tools/Build-Config.ps1
    if ($Action -eq 'package' -and !(Test-Path -LiteralPath (Get-XmbUpdateKeyFile) -PathType Leaf)) {
        throw 'Packaging requires the existing XMediaBar update signing profile. Use build.ps1 test for local verification.'
    }
    Write-XmbConfig $version $UpdateBase "$pwd/build/xmb_build.h"
    $convert = Join-Path (Split-Path -Parent $tc.Link) 'cvtres.exe'
    $toolKey = Get-XmbBuildKey @($tc.Cl,$tc.Link,'tools/Toolchain.ps1') @(
        $tc.Tools,$tc.Sdk,$env:INCLUDE,$env:LIB,$env:CL,$env:_CL_,$env:LINK,$env:_LINK_)
    $headers = (Get-ChildItem -Path src/native/*.hpp).FullName
    $nativeKey = Get-XmbBuildKey ($headers + 'build/xmb_build.h') (@($toolKey) + $flags)
    $objects = @()
    $pending = @()
    $keys = @{}
    foreach ($source in Get-ChildItem -Path src/native/*.cpp) {
        $object = "build/obj/$($source.BaseName).obj"
        $objects += $object
        $inputsForObject = @($source.FullName)
        if ($source.BaseName -eq 'bridge') { $inputsForObject += $imports }
        $key = Get-XmbBuildKey $inputsForObject @($nativeKey)
        if ($Rebuild -or !(Test-XmbBuildOutput $key @($object))) {
            $pending += $source.FullName
            $keys[$object] = $key
        }
    }
    if ($pending.Count) {
        Invoke-XmbTool $tc.Cl ($flags + @('/c','/MP4','/Fo:build\obj\') + $pending)
        foreach ($object in $keys.Keys) { Save-XmbBuildOutput $keys[$object] @($object) }
    }
    $linkOptions = @('/NOLOGO','/DLL','/MACHINE:X64','/OPT:REF','/OPT:ICF','/OUT:build/xmbhost.dll','/IMPLIB:build/xmbhost.lib')
    $hostKey = Get-XmbBuildKey $objects (@($toolKey) + $linkOptions + $libraries)
    Invoke-XmbBuildStep $hostKey @('build/xmbhost.dll','build/xmbhost.lib') {
        Invoke-XmbTool $tc.Link ($linkOptions + $objects + $libraries)
    } -Force:$Rebuild

    $iconKey = Get-XmbBuildKey @('tools/New-Icon.ps1')
    Invoke-XmbBuildStep $iconKey @('build/app.ico') { ./tools/New-Icon.ps1 } -Force:$Rebuild
    $rcKey = Get-XmbBuildKey @($tc.Rc,'build/xmb_build.h','build/app.ico') @($tc.Sdk,$env:INCLUDE)
    $linkFlags = $flags + @('src/link/main.cpp','/Fo:build/link.obj','/Fe:build/XMBLink.exe','build/link.res',
        '/link','/SUBSYSTEM:WINDOWS','shell32.lib','advapi32.lib','wtsapi32.lib')
    $helperKey = Get-XmbBuildKey @('src/link/main.cpp','src/native/player_link.hpp','resources/link.rc') (@($toolKey,$rcKey) + $linkFlags)
    Invoke-XmbBuildStep $helperKey @('build/XMBLink.exe') {
        Invoke-XmbTool $tc.Rc @('/nologo','/Ibuild','/fo','build/link.res','resources/link.rc')
        Invoke-XmbTool $tc.Cl $linkFlags
    } -Force:$Rebuild
    $resourceKey = Get-XmbBuildKey @($convert,'resources/app.rc','resources/app.manifest') @($rcKey)
    Invoke-XmbBuildStep $resourceKey @('build/xmb_resource.obj') {
        Invoke-XmbTool $tc.Rc @('/nologo','/Ibuild','/fo','build/app.res','resources/app.rc')
        Invoke-XmbTool $convert @('/NOLOGO','/MACHINE:X64','/OUT:build/xmb_resource.obj','build/app.res')
    } -Force:$Rebuild

    $xtsFlags = @('src/main.xts','--locked','--release','--link','build/xmb_resource.obj','--link','build/xmbhost.lib')
    if (!$WholeProgram -and $Action -ne 'package') {
        $xtsFlags += '--incremental'
        if ($Rebuild -or $Action -eq 'measure') { $xtsFlags += '--no-cache' }
        else { $xtsFlags += @('--cache-dir','build/xts-cache') }
    } else { $xtsFlags += '--no-cache' }
    if ($VerbosePreference -eq 'Continue') { $xtsFlags += '--verbose' }
    if ($Action -eq 'measure') {
        # Keep instrumented executables out of the portable and MSI inputs.
        Invoke-XmbTool $compilerFile.FullName ($xtsFlags + @('--metrics','-o','build/XMediaBar.Metrics.exe'))
        return
    }
    $console = './build/XMediaBar.Cli.exe'
    $gui = './build/XMediaBar.exe'
    Invoke-XmbTool $compilerFile.FullName ($xtsFlags + @('-o',$console))
    $guiKey = Get-XmbBuildKey @($tc.Edit,$console) @('/SUBSYSTEM:WINDOWS')
    Invoke-XmbBuildStep $guiKey @($gui) {
        Copy-Item -LiteralPath $console -Destination $gui -Force
        Invoke-XmbTool $tc.Edit @('/NOLOGO','/SUBSYSTEM:WINDOWS',$gui)
    } -Force:$Rebuild
    if ($Action -in 'test','package') {
        ./tests/build_cache.ps1
        ./tests/host_imports.ps1 -Header $imports -Toolchain $Toolchain
        & "$frameRoot/build.ps1" test -Compiler $compilerFile.FullName -Toolchain $Toolchain
        Invoke-XmbTool $compilerFile.FullName @('tests/timing.xts','--release','--no-alloc','--no-cache','-o','build/timing.exe')
        Invoke-XmbTool './build/timing.exe' @()
        $modules = @('common','folders','aimp','desktop','accessibility','http','image','artwork','lyrics','lyrics_sources','tag_lyrics','lyric_catalog','qq_lyrics','media','players','cloud_queue','audio','spectrum','preferences','placement','spotify_data','oauth')
        $testObjects = @($modules | ForEach-Object { "build/obj/$_.obj" })
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/native_tests.obj','tests/native_tests.cpp','/Fe:build/native_tests.exe') + $testObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/native_tests.exe' @()
        $diagnosticObjects = @('build/obj/common.obj','build/obj/diagnostics.obj','build/obj/diagnostic_store.obj')
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/diagnostic_tests.obj','tests/diagnostics.cpp','/Fe:build/diagnostic_tests.exe') + $diagnosticObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/diagnostic_tests.exe' @()
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/diagnostic_ui.obj','tests/diagnostic_ui.cpp','/Fe:build/diagnostic_ui.exe') + $objects + @('/link') + $libraries)
        Invoke-XmbTool './build/diagnostic_ui.exe' @()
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
        $clientObjects = @('common','folders','players','cloud_queue','aimp','image','artwork','lyrics','lyrics_sources','tag_lyrics','lyric_catalog','qq_lyrics') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/client_protocols.obj','tests/client_protocols.cpp','/Fe:build/client_protocols.exe') + $clientObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/client_protocols.exe' @()
        $desktopObjects = @('common','aimp','desktop','accessibility','image') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/desktop_protocols.obj','tests/desktop_protocols.cpp','/Fe:build/desktop_protocols.exe') + $desktopObjects + @('/link') + $libraries)
        Invoke-XmbTool './build/desktop_protocols.exe' @()
        ./tests/config.ps1
        ./tests/update_signing.ps1
        # Keep OAuth symbols for the app while supplying only a closed, in-memory
        # update feed. This exercises both the worker and the real settings hooks.
        # The offline test supplies its own transport and ephemeral signing identity.
        $releaseObjects=@($objects | Where-Object { $_ -notin 'build/obj/http.obj','build/obj/update_key.obj' })
        Invoke-XmbTool $tc.Cl ($flags + @('/DXMB_TEST_PUBLISHER','/c','/Fo:build/release_http.obj','src/native/http.cpp'))
        Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/releases.obj','tests/releases.cpp','build/release_http.obj','/Fe:build/releases.exe') + $releaseObjects + @('/link') + $libraries)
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
    if ($Action -eq 'package') {
        # Check the final package with an older version number and the same
        # production public key. This executable has no installation step.
        $prior='build/fixtures/update-gate'
        [void][IO.Directory]::CreateDirectory("$pwd/$prior")
        Write-XmbConfig '0.0.0-dev' '' "$pwd/$prior/xmb_build.h"
        $gateObjects=@('common','http','github_release','update_key') | ForEach-Object { "build/obj/$_.obj" }
        Invoke-XmbTool $tc.Cl (@("/I$prior") + $flags + @('/MP2',"/Fo:$prior/","/Fe:$prior/update_gate.exe",
            'tests/update_gate.cpp','src/native/release.cpp') + $gateObjects + @('/link') + $libraries)
        ./tools/Package.ps1 -Version $version
        Invoke-XmbTool "$prior/update_gate.exe" @('dist/XMediaBar-win-x64.json')
    }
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
