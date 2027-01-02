#requires -Version 7.2
# Isolate all SDK path changes in the caller's build process.
function Get-NativeToolchain {
    $locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $locator)) { throw 'Install Visual Studio Build Tools with C++ x64 tools.' }
    $vs = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'The Visual Studio x64 C++ build tools were not found.' }
    $version = (Get-Content -LiteralPath "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt" -Raw).Trim()
    $vc = "$vs\VC\Tools\MSVC\$version"
    $kits = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
    $sdk = (Get-ChildItem -Directory -LiteralPath "$kits\Include" |
        Where-Object { Test-Path "$($_.FullName)\cppwinrt\winrt\Windows.Media.Control.h" } |
        Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
    if (!$sdk) { throw 'Install the Windows SDK including C++/WinRT.' }
    $inc = "$kits\Include\$sdk"
    $lib = "$kits\Lib\$sdk"
    $env:INCLUDE = "$vc\include;$inc\ucrt;$inc\shared;$inc\um;$inc\winrt;$inc\cppwinrt"
    $env:LIB = "$vc\lib\x64;$lib\um\x64;$lib\ucrt\x64"
    $bin = "$vc\bin\Hostx64\x64"
    [pscustomobject]@{
        Cl = "$bin\cl.exe"; Link = "$bin\link.exe"; Edit = "$bin\editbin.exe"
        Rc = "$kits\bin\$sdk\x64\rc.exe"; Sdk = $sdk; Tools = $version
    }
}

function Invoke-XmbTool([string]$File, [string[]]$Options) {
    & $File @Options
    if ($LASTEXITCODE -ne 0) { throw "$File failed with exit code $LASTEXITCODE" }
}

function Get-XmbCompileFlags {
    # C++/WinRT error metadata can embed the absolute checkout path in DLLs.
    @('/nologo','/std:c++20','/Zc:__cplusplus','/permissive-','/utf-8','/EHsc','/MT','/O2','/W4',
      '/D_WIN32_WINNT=0x0A00','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX',
      '/DWINRT_NO_SOURCE_LOCATION','/Isrc/native','/Ibuild')
}

function Get-XmbSystemLibraries {
    @('windowsapp.lib','user32.lib','shell32.lib','ole32.lib','oleaut32.lib','uuid.lib',
      'propsys.lib','windowscodecs.lib','gdi32.lib','comctl32.lib','comdlg32.lib',
      'shlwapi.lib','advapi32.lib','dwmapi.lib','winhttp.lib','mmdevapi.lib','avrt.lib',
      'xmllite.lib','uxtheme.lib','uiautomationcore.lib','version.lib','normaliz.lib','shcore.lib',
      'ws2_32.lib','bcrypt.lib','crypt32.lib','imm32.lib','wintrust.lib','msi.lib')
}
