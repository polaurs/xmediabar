# Schema and standard actions of a per-user MSI. No executable custom actions.
$schema = @(
    'AppSearch|Property:CHAR(72) NOT NULL,Signature_:CHAR(72) NOT NULL|Property,Signature_'
    # AppSearch queries Signature before trying the locators. Keep the table
    # empty so WinBuild resolves to a raw registry value, not a file search.
    'Signature|Signature:CHAR(72) NOT NULL,FileName:CHAR(255) NOT NULL,MinVersion:CHAR(20),MaxVersion:CHAR(20),MinSize:LONG,MaxSize:LONG,MinDate:LONG,MaxDate:LONG,Languages:CHAR(255)|Signature'
    'RegLocator|Signature_:CHAR(72) NOT NULL,Root:SHORT NOT NULL,Key:CHAR(255) NOT NULL,Name:CHAR(255),Type:SHORT|Signature_'
    'Property|Property:CHAR(72) NOT NULL,Value:CHAR(0) NOT NULL LOCALIZABLE|Property'
    'Directory|Directory:CHAR(72) NOT NULL,Directory_Parent:CHAR(72),DefaultDir:CHAR(255) NOT NULL LOCALIZABLE|Directory'
    'Component|Component:CHAR(72) NOT NULL,ComponentId:CHAR(38),Directory_:CHAR(72) NOT NULL,Attributes:SHORT NOT NULL,Condition:CHAR(255),KeyPath:CHAR(72)|Component'
    'Feature|Feature:CHAR(38) NOT NULL,Feature_Parent:CHAR(38),Title:CHAR(64) LOCALIZABLE,Description:CHAR(255) LOCALIZABLE,Display:SHORT,Level:SHORT NOT NULL,Directory_:CHAR(72),Attributes:SHORT NOT NULL|Feature'
    'FeatureComponents|Feature_:CHAR(38) NOT NULL,Component_:CHAR(72) NOT NULL|Feature_,Component_'
    'File|File:CHAR(72) NOT NULL,Component_:CHAR(72) NOT NULL,FileName:CHAR(255) NOT NULL LOCALIZABLE,FileSize:LONG NOT NULL,Version:CHAR(72),Language:CHAR(20),Attributes:SHORT,Sequence:SHORT NOT NULL|File'
    'Media|DiskId:SHORT NOT NULL,LastSequence:SHORT NOT NULL,DiskPrompt:CHAR(64) LOCALIZABLE,Cabinet:CHAR(255),VolumeLabel:CHAR(32),Source:CHAR(72)|DiskId'
    'Registry|Registry:CHAR(72) NOT NULL,Root:SHORT NOT NULL,Key:CHAR(255) NOT NULL LOCALIZABLE,Name:CHAR(255) LOCALIZABLE,Value:CHAR(0) LOCALIZABLE,Component_:CHAR(72) NOT NULL|Registry'
    'Shortcut|Shortcut:CHAR(72) NOT NULL,Directory_:CHAR(72) NOT NULL,Name:CHAR(128) NOT NULL LOCALIZABLE,Component_:CHAR(72) NOT NULL,Target:CHAR(72) NOT NULL,Arguments:CHAR(255),Description:CHAR(255) LOCALIZABLE,Hotkey:SHORT,Icon_:CHAR(72),IconIndex:SHORT,ShowCmd:SHORT,WkDir:CHAR(72),DisplayResourceDLL:CHAR(255),DisplayResourceId:SHORT,DescriptionResourceDLL:CHAR(255),DescriptionResourceId:SHORT|Shortcut'
    'Icon|Name:CHAR(72) NOT NULL,Data:OBJECT NOT NULL|Name'
    'RemoveFile|FileKey:CHAR(72) NOT NULL,Component_:CHAR(72) NOT NULL,FileName:CHAR(255) LOCALIZABLE,DirProperty:CHAR(72) NOT NULL,InstallMode:SHORT NOT NULL|FileKey'
    'LaunchCondition|Condition:CHAR(255) NOT NULL,Description:CHAR(255) NOT NULL LOCALIZABLE|Condition'
    'Upgrade|UpgradeCode:CHAR(38) NOT NULL,VersionMin:CHAR(20),VersionMax:CHAR(20),Language:CHAR(255),Attributes:LONG NOT NULL,Remove:CHAR(255),ActionProperty:CHAR(72) NOT NULL|UpgradeCode,VersionMin,VersionMax,Language,Attributes'
    'InstallUISequence|Action:CHAR(72) NOT NULL,Condition:CHAR(255),Sequence:SHORT|Action'
    'InstallExecuteSequence|Action:CHAR(72) NOT NULL,Condition:CHAR(255),Sequence:SHORT|Action'
    'Dialog|Dialog:CHAR(72) NOT NULL,HCentering:SHORT NOT NULL,VCentering:SHORT NOT NULL,Width:SHORT NOT NULL,Height:SHORT NOT NULL,Attributes:LONG,Title:CHAR(128) LOCALIZABLE,Control_First:CHAR(50) NOT NULL,Control_Default:CHAR(50),Control_Cancel:CHAR(50)|Dialog'
    'Control|Dialog_:CHAR(72) NOT NULL,Control:CHAR(50) NOT NULL,Type:CHAR(20) NOT NULL,X:SHORT NOT NULL,Y:SHORT NOT NULL,Width:SHORT NOT NULL,Height:SHORT NOT NULL,Attributes:LONG,Property:CHAR(50),Text:CHAR(0) LOCALIZABLE,Control_Next:CHAR(50),Help:CHAR(50) LOCALIZABLE|Dialog_,Control'
    'ControlEvent|Dialog_:CHAR(72) NOT NULL,Control_:CHAR(50) NOT NULL,Event:CHAR(50) NOT NULL,Argument:CHAR(255) NOT NULL,Condition:CHAR(255),Ordering:SHORT|Dialog_,Control_,Event,Argument,Condition'
    'TextStyle|TextStyle:CHAR(72) NOT NULL,FaceName:CHAR(32) NOT NULL,Size:SHORT NOT NULL,Color:LONG,StyleBits:SHORT|TextStyle'
)
foreach ($row in $schema) {
    $table,$structure,$keys = $row.Split('|')
    $cols = @($structure.Split(',') | ForEach-Object { $name,$spec=$_.Split(':'); "~$name~ $spec" })
    $pk = @($keys.Split(',') | ForEach-Object { "~$_~" })
    Invoke-MsiQuery $database "CREATE TABLE ~$table~ ($($cols -join ', ') PRIMARY KEY $($pk -join ', '))"
}
$common = [ordered]@{FindRelatedProducts=25; AppSearch=50; LaunchConditions=100; CostInitialize=800; FileCost=900; CostFinalize=1000}
$execute = [ordered]@{
    InstallValidate=1400; InstallInitialize=1500; RemoveExistingProducts=1501
    ProcessComponents=1600; UnpublishFeatures=1800; RemoveRegistryValues=2600; RemoveShortcuts=3200
    RemoveFiles=3500; InstallFiles=4000; CreateShortcuts=4500; WriteRegistryValues=5000
    RegisterUser=6000; RegisterProduct=6100; PublishFeatures=6300; PublishProduct=6400; InstallFinalize=6600
}
foreach ($sequence in 'InstallUISequence','InstallExecuteSequence') {
    foreach ($step in $common.GetEnumerator()) {
        Add-MsiRecord $sequence 'Action,Sequence' @($step.Key,$step.Value)
    }
}
foreach ($step in $execute.GetEnumerator()) {
    Add-MsiRecord InstallExecuteSequence 'Action,Sequence' @($step.Key,$step.Value)
}
Add-MsiRecord InstallUISequence 'Action,Condition,Sequence' @('Confirm','NOT Installed AND NOT REMOVE',1200)
Add-MsiRecord InstallUISequence 'Action,Sequence' @('ExecuteAction',1300)
# The -1 termination flag is reserved for successful completion. A repeated
# double-click also gets a visible result. Never open the app from setup.
Add-MsiRecord InstallUISequence 'Action,Condition,Sequence' @(
    'XmbReady','UILevel = 5 AND NOT REMOVE AND NOT UPGRADINGPRODUCTCODE',-1)
Add-MsiRecord Dialog 'Dialog,HCentering,VCentering,Width,Height,Attributes,Title,Control_First,Control_Default,Control_Cancel' @(
    'Confirm',50,50,330,158,3,'XMediaBar Setup','Proceed','Proceed','Cancel')
Add-MsiRecord TextStyle 'TextStyle,FaceName,Size' @('Body','Segoe UI',9)
Add-MsiRecord TextStyle 'TextStyle,FaceName,Size,StyleBits' @('Title','Segoe UI',12,1)
$fields='Dialog_,Control,Type,X,Y,Width,Height,Attributes,Text,Control_Next'
Add-MsiRecord Control $fields @('Confirm','Heading','Text',16,12,290,24,3,'{\Title}XMediaBar  [ProductVersion]',$null)
Add-MsiRecord Control $fields @('Confirm','Desc','Text',16,42,300,29,3,'Install or update for your Windows account. A Start menu shortcut will be created. Close XMediaBar before updating.',$null)
Add-MsiRecord Control $fields @('Confirm','Path','Text',16,78,300,29,3,'[INSTALLDIR]',$null)
Add-MsiRecord Control $fields @('Confirm','Proceed','PushButton',163,118,70,23,3,'&Install','Cancel')
Add-MsiRecord Control $fields @('Confirm','Cancel','PushButton',242,118,70,23,3,'&Cancel','Proceed')
Add-MsiRecord ControlEvent 'Dialog_,Control_,Event,Argument,Condition,Ordering' @('Confirm','Proceed','EndDialog','Return','1',1)
Add-MsiRecord ControlEvent 'Dialog_,Control_,Event,Argument,Condition,Ordering' @('Confirm','Cancel','EndDialog','Exit','1',1)
Add-MsiRecord Dialog 'Dialog,HCentering,VCentering,Width,Height,Attributes,Title,Control_First,Control_Default,Control_Cancel' @(
    'XmbReady',50,50,330,158,3,'XMediaBar Setup','Finish','Finish','Finish')
Add-MsiRecord Control $fields @('XmbReady','Heading','Text',16,12,300,24,3,'{\Title}XMediaBar [ProductVersion] is installed',$null)
Add-MsiRecord Control $fields @('XmbReady','LaunchHint','Text',16,43,300,30,3,'Open the Start menu and search for XMediaBar to launch it. Setup does not start the app automatically.',$null)
Add-MsiRecord Control $fields @('XmbReady','Path','Text',16,80,300,30,3,'[INSTALLDIR]XMediaBar.exe',$null)
Add-MsiRecord Control $fields @('XmbReady','Finish','PushButton',242,118,70,23,3,'&Finish','Finish')
Add-MsiRecord ControlEvent 'Dialog_,Control_,Event,Argument,Condition,Ordering' @('XmbReady','Finish','EndDialog','Return','1',1)
