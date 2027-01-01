param([Parameter(Mandatory)][string]$Version,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/Msi.ps1"
$dir = [IO.Path]::GetFullPath('build/msi',"$pwd")
[void][IO.Directory]::CreateDirectory($dir)
$packagePath = [IO.Path]::GetFullPath($Output,"$pwd")
$releaseVersion = ($Version -split '-')[0]
if ($releaseVersion -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid application version' }
$payload = [ordered]@{
    XMBExe = 'XMediaBar.exe'
    XMBHost = 'xmbhost.dll'
    XMBLink = 'XMBLink.exe'
    XMBHelp = 'START.txt'
    XMBLicense = 'LICENSE.txt'
    XMBRuntime = 'XTSC.txt'
}
$ddf = @(
    '.OPTION EXPLICIT'
    '.Set CabinetNameTemplate=payload.cab'
    '.Set DiskDirectoryTemplate=.'
    '.Set CompressionType=MSZIP'
    '.Set Cabinet=on'
    '.Set Compress=on'
    '.Set MaxDiskSize=0'
    '.Set MaxCabinetSize=0'
)
foreach($pair in $payload.GetEnumerator()) {
    Copy-Item -LiteralPath "build/portable/$($pair.Value)" -Destination "$dir/$($pair.Value)" -Force
    $ddf += "$($pair.Value) $($pair.Key)"
}
Push-Location $dir
try {
    Set-Content 'payload.ddf' -Value $ddf -Encoding ascii
    $cab = & makecab.exe /V0 /F payload.ddf
    if ($LASTEXITCODE) { throw "Cabinet build failed. $cab" }
} finally { Pop-Location }

$installer=New-Object -ComObject WindowsInstaller.Installer
$database=Invoke-MsiMethod $installer OpenDatabase @($packagePath,3)
. "$PSScriptRoot/MsiSchema.ps1"

$upgrade='{26AA3EA6-DC47-49CE-98CF-BA49A7E57982}'
$product=[guid]::NewGuid().ToString('B').ToUpperInvariant()
$package=[guid]::NewGuid().ToString('B').ToUpperInvariant()
$props = [ordered]@{
    ProductName='XMediaBar'; ProductCode=$product; ProductVersion=$releaseVersion
    UpgradeCode=$upgrade; ProductLanguage='1033'; Manufacturer='XMediaBar'
    ARPNOMODIFY='1'; ARPPRODUCTICON='XMediaBar.ico'; INSTALLLEVEL='1'
    DefaultUIFont='Body'; SecureCustomProperties='XMBOLDER;XMBNEWER;XMBBUILD'
}
foreach($pair in $props.GetEnumerator()) { Add-MsiRecord Property 'Property,Value' @($pair.Key,$pair.Value) }
Add-MsiRecord Upgrade 'UpgradeCode,VersionMax,Attributes,ActionProperty' @($upgrade,$releaseVersion,512,'XMBOLDER')
Add-MsiRecord Upgrade 'UpgradeCode,VersionMin,Attributes,ActionProperty' @($upgrade,$releaseVersion,2,'XMBNEWER')
Add-MsiRecord LaunchCondition 'Condition,Description' @('Installed OR NOT XMBNEWER','A newer version of XMediaBar is installed.')
Add-MsiRecord RegLocator 'Signature_,Root,Key,Name,Type' @(
    'WinBuild',2,'SOFTWARE\Microsoft\Windows NT\CurrentVersion','CurrentBuildNumber',18)
Add-MsiRecord AppSearch 'Property,Signature_' @('XMBBUILD','WinBuild')
Add-MsiRecord LaunchCondition 'Condition,Description' @('Installed OR (VersionNT64 AND XMBBUILD >= 17763)','This application requires 64-bit Windows 10 1809 or newer.')
Add-MsiRecord Directory 'Directory,DefaultDir' @('TARGETDIR','SourceDir')
Add-MsiRecord Directory 'Directory,Directory_Parent,DefaultDir' @('LocalAppDataFolder','TARGETDIR','.')
Add-MsiRecord Directory 'Directory,Directory_Parent,DefaultDir' @('Apps','LocalAppDataFolder','Programs')
Add-MsiRecord Directory 'Directory,Directory_Parent,DefaultDir' @('INSTALLDIR','Apps','XMEDIA~1|XMediaBar')
Add-MsiRecord Directory 'Directory,Directory_Parent,DefaultDir' @('ProgramMenuFolder','TARGETDIR','.')
Add-MsiRecord Component 'Component,ComponentId,Directory_,Attributes,KeyPath' @(
    'Desktop','{F8CC4DF2-035E-4D88-9DA6-B4CEB97B3C5E}','INSTALLDIR',260,'AppRecord')
Add-MsiRecord Registry 'Registry,Root,Key,Name,Value,Component_' @(
    'AppRecord',1,'Software\XMediaBar\Setup','Version',$Version,'Desktop')
Add-MsiRecord Feature 'Feature,Title,Display,Level,Directory_,Attributes' @('Main','XMediaBar',1,1,'INSTALLDIR',0)
Add-MsiRecord FeatureComponents 'Feature_,Component_' @('Main','Desktop')
Add-MsiRecord Shortcut 'Shortcut,Directory_,Name,Component_,Target,Description,ShowCmd,WkDir' @(
    'Start','ProgramMenuFolder','XMEDIA~1|XMediaBar','Desktop','[#XMBExe]','XMediaBar',1,'INSTALLDIR')
Add-MsiRecord RemoveFile 'FileKey,Component_,DirProperty,InstallMode' @('AppDirectory','Desktop','INSTALLDIR',2)
$idx=0
foreach ($pair in $payload.GetEnumerator()) {
    $idx++
    $path=Get-Item "$dir/$($pair.Value)"
    $fileName=$pair.Value
    $fileVersion=$null
    if ($pair.Key -eq 'XMBExe') { $fileName='XMEDIA~1.EXE|XMediaBar.exe'; $fileVersion="$releaseVersion.0" }
    if ($pair.Key -eq 'XMBLink') { $fileVersion="$releaseVersion.0" }
    Add-MsiRecord File 'File,Component_,FileName,FileSize,Version,Attributes,Sequence' @(
        $pair.Key,'Desktop',$fileName,[int]$path.Length,$fileVersion,16384,$idx)
}
Add-MsiRecord Media 'DiskId,LastSequence,Cabinet' @(1,$idx,'#payload.cab')
Add-MsiRecord '_Streams' 'Name,Data' @('payload.cab',"$dir/payload.cab") 1
Add-MsiRecord Icon 'Name,Data' @('XMediaBar.ico',"$pwd/build/app.ico") 1

# x64, compressed, long names, standard user privileges.
$summary=Get-MsiProperty $database SummaryInformation @(20)
$metadata=@{1=1252;2='Installation Database';3='XMediaBar';4='XMediaBar';5='Installer';7='x64;1033';9=$package;14=500;15=10;18='XMediaBar Build'}
foreach ($item in $metadata.GetEnumerator()) { Set-MsiProperty $summary Property @($item.Key,$item.Value) }
[void](Invoke-MsiMethod $summary Persist)
[void](Invoke-MsiMethod $database Commit)
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($summary)
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($database)
Write-Host "MSI authored: $packagePath"
