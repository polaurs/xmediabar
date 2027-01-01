# Requires ./build.ps1 build. Creates a test-only copy of the UI program with
# a locally published synthetic session and disabled audio/network providers.
param([switch]$Run)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $cc=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    [void][IO.Directory]::CreateDirectory("$pwd\build\session-ui\lyrics")
    Copy-Item -LiteralPath build/XMediaBar.Cli.exe -Destination build/session-ui/XmbUiFixture.exe -Force
    Copy-Item -LiteralPath build/XMediaBar.Cli.exe -Destination build/session-ui/XmbCloudMusicFixture.exe -Force
    $all=@(Get-ChildItem src/native/*.cpp | Where-Object BaseName -NotIn 'app','state','common','http' |
        ForEach-Object { "build/obj/$($_.BaseName).obj" })
    $all += @('build/session-ui/session_ui.obj','build/session-ui/app.obj','build/session-ui/state.obj')
    $all += @('build/session-ui/common.obj','build/session-ui/http.obj')
    Invoke-XmbTool $tc.Cl ($cc + @('/DXMB_TEST_PUBLISHER','/c','/MP4','/Fo:build\session-ui\','src/native/app.cpp','src/native/state.cpp','src/native/common.cpp','src/native/http.cpp','tests/session_ui.cpp'))
    Invoke-XmbTool $tc.Link (@('/NOLOGO','/DLL','/MACHINE:X64','/OPT:REF','/OPT:ICF','/OUT:build/session-ui/xmbhost.dll') + $all + $libs)
    if ($Run) {
        Invoke-XmbTool './build/session-ui/XmbUiFixture.exe' @()
        Invoke-XmbTool './build/session-ui/XmbCloudMusicFixture.exe' @()
    }
} finally { Pop-Location }
