# Windows Installer 5 Automation. Only database authoring and read-back.
function Invoke-MsiMethod([object]$Object,[string]$Member,[object[]]$Values = @()) {
    $Object.GetType().InvokeMember($Member,'InvokeMethod',$null,$Object,$Values)
}
function Get-MsiProperty([object]$Object,[string]$Member,[object[]]$Values = @()) {
    $Object.GetType().InvokeMember($Member,'GetProperty',$null,$Object,$Values)
}
function Set-MsiProperty([object]$Object,[string]$Member,[object[]]$Values) {
    [void]$Object.GetType().InvokeMember($Member,'SetProperty',$null,$Object,$Values)
}
function Invoke-MsiQuery([object]$Database,[string]$Sql,[object]$Record = $null) {
    $view = Invoke-MsiMethod $Database OpenView @($Sql.Replace('~',[char]96))
    try {
        if ($null -eq $Record) { [void](Invoke-MsiMethod $view Execute) }
        else { [void](Invoke-MsiMethod $view Execute @($Record)) }
    } catch { throw "Windows Installer rejected $Sql. $_" }
    finally {
        [void](Invoke-MsiMethod $view Close)
        [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
    }
}
function Add-MsiRecord([string]$Table,[string]$Columns,[object[]]$Values,[int]$StreamIndex = -1) {
    $names = $Columns.Split(',')
    if ($names.Count -ne $Values.Count) { throw "Wrong number of fields for $Table" }
    $record = Invoke-MsiMethod $installer CreateRecord @([int]$Values.Count)
    $fields = @()
    $arguments = @()
    for ($i=0; $i -lt $Values.Count; $i++) {
        $fields += "~$($names[$i])~"
        $arguments += '?'
        if ($null -eq $Values[$i]) { continue }
        if ($i -eq $StreamIndex) {
            [void](Invoke-MsiMethod $record SetStream @(($i+1),[string]$Values[$i]))
        } elseif ($Values[$i] -is [int]) {
            Set-MsiProperty $record IntegerData @(($i+1),$Values[$i])
        } else {
            Set-MsiProperty $record StringData @(($i+1),[string]$Values[$i])
        }
    }
    try { Invoke-MsiQuery $database "INSERT INTO ~$Table~ ($($fields -join ',')) VALUES ($($arguments -join ','))" $record }
    finally { [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($record) }
}
function Get-MsiColumn([object]$Database,[string]$Sql) {
    $view = Invoke-MsiMethod $Database OpenView @($Sql.Replace('~',[char]96))
    try {
        [void](Invoke-MsiMethod $view Execute)
        while ($null -ne ($row = Invoke-MsiMethod $view Fetch)) {
            Get-MsiProperty $row StringData @(1)
        }
    } finally {
        [void](Invoke-MsiMethod $view Close)
        [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
    }
}
