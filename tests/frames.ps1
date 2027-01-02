# Read back only the off-screen DIBs emitted during this build.
param([Parameter(Mandatory)][datetime]$Since,[string]$Folder='build/shots')
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$Folder=(Get-Item -LiteralPath $Folder).FullName
$shots = @(Get-ChildItem -LiteralPath $Folder -Filter '*.png' | Where-Object LastWriteTimeUtc -ge $Since)
if ($shots.Count -ne 209) { throw "Expected 209 new images, got $($shots.Count)" }
$scenes = @($shots | Where-Object Name -Like 'scene-*')
if ($scenes.Count -ne 29 -or @($scenes | Get-FileHash | Select-Object -ExpandProperty Hash -Unique).Count -ne 29) {
    throw 'The 29 full-sized scenes must be different.'
}
$expected = @{
    '01-bar.png'='368x42'; '04-bar.png'='736x84'; '01-panel.png'='420x554'; '04-panel.png'='630x831'
    '01-card.png'='376x478'; '02-card.png'='376x150'; '01-game.png'='360x38'; '02-game.png'='380x48'
    '01-focus.png'='1140x696'; '04-focus.png'='836x540'; '06-focus.png'='646x918'
    '01-settings.png'='836x636'; '10-focus.png'='1140x696'
    '30-float.png'='220x48'; '31-float.png'='531x201'; '32-float.png'='465x99'
    '33-float.png'='380x44'; '34-peek.png'='324x118'; '34-panel.png'='376x150'
    '35-panel.png'='420x368'; '38-float.png'='208x66'; '41-float.png'='328x96'
    '23-float.png'='108x108'; '37-deck.png'='412x544'; '38-deck.png'='309x408'; '39-deck.png'='618x816'
    '42-focus.png'='1140x696'; '43-focus.png'='1140x696'
    '44-settings.png'='836x636'; '45-settings.png'='836x636'
    '46-settings.png'='836x636'
    '47-settings.png'='836x636'; '48-settings.png'='836x636'; '49-settings.png'='1254x954'
    '50-settings.png'='836x636'; '51-settings.png'='836x636'
    '50-peek.png'='272x76'; '51-peek.png'='272x76'; '52-peek.png'='408x114'
    '53-settings.png'='836x636'; '62-settings.png'='836x636'
    '63-settings.png'='1254x954'; '64-settings.png'='836x636'
    '65-settings.png'='836x636'; '66-settings.png'='836x636'
    '67-settings.png'='1254x954'; '68-settings.png'='836x636'; '69-settings.png'='836x636'
    '70-panel.png'='630x831'; '71-panel.png'='630x831'; '72-settings.png'='1254x954'
    '73-settings.png'='836x636'; '74-settings.png'='1254x954'; '75-panel.png'='420x554'; '75-card.png'='376x478'
    '76-settings.png'='836x636'; '77-settings.png'='1254x954'; '78-settings.png'='1254x954'; '79-settings.png'='836x636'
    '80-settings.png'='836x636'; '81-settings.png'='836x636'; '82-settings.png'='1254x954'; '83-settings.png'='1254x954'
    '80-quick.png'='352x436'; '82-quick.png'='528x654'; '81-float.png'='405x72'; '83-float.png'='618x99'
    '87-settings.png'='836x636'
    '88-panel.png'='420x554'; '88-bar.png'='570x66'; '88-card.png'='376x478'
    '89-panel.png'='630x831'; '90-panel.png'='420x554'; '90-bar.png'='570x66'
    '91-settings.png'='1254x954'; '92-settings.png'='836x636'
    '93-settings.png'='1254x954'; '94-settings.png'='836x636'
    '99-settings.png'='836x636'; '100-settings.png'='1254x954'; '109-settings.png'='1254x954'
    '101-bar.png'='570x66'; '102-bar.png'='570x66'
}
foreach ($n in 95..108) {
    $expected["$n-float.png"]=if ($n -in 99,100) {'438x72'} elseif ($n -ge 107) {'618x99'} else {'531x201'}
}
foreach ($n in 80..87) { $expected["$n-bar.png"]='570x66' }
foreach ($series in @(@(80,81,82,83),@(81,84,85),@(81,86))) {
    $hashes = @($series | ForEach-Object { (Get-FileHash (Join-Path $Folder "$_-bar.png")).Hash } | Sort-Object -Unique)
    if ($hashes.Count -ne $series.Count) { throw 'Material, meter or edge animation comparison failed' }
}
$effects = @(54..61 | ForEach-Object { $expected["$_-focus.png"]='1140x696'; "$_-focus.png" })
if (@($shots | Where-Object Name -In $effects | Get-FileHash | Select-Object -ExpandProperty Hash -Unique).Count -ne 8) {
    throw 'The eight lyric effects over the same scene must be different.'
}
foreach ($required in $expected.Keys) { if ($required -notin $shots.Name) { throw "Missing $required" } }
foreach ($shot in $shots) {
    $image=[System.Drawing.Bitmap]::new($shot.FullName)
    try {
        $size = "$($image.Width)x$($image.Height)"
        if ($expected.ContainsKey($shot.Name) -and $size -ne $expected[$shot.Name]) {
            throw "Wrong size ($size) in $($shot.Name)"
        }
        if ($shot.Name -eq '43-focus.png') {
            if ($image.GetPixel(0,0).A -lt 245) { throw 'Fullscreen background has a transparent corner' }
        } elseif ($image.GetPixel(0,0).A -gt 18) { throw "Missing rounded corner in $($shot.Name)" }
        $colors = [Collections.Generic.HashSet[int]]::new()
        for ($y=1; $y -lt $image.Height; $y += [Math]::Max(1,[int]($image.Height / 19))) {
            for ($x=1; $x -lt $image.Width; $x += [Math]::Max(1,[int]($image.Width / 29))) {
                [void]$colors.Add($image.GetPixel($x,$y).ToArgb())
            }
        }
        if ($colors.Count -lt 14) { throw "Unexpectedly flat pixels in $($shot.Name)" }
    } finally { $image.Dispose() }
}
# The music, text, controls and other drawing parameters are identical.
# Check that changing just one property really changes its intended pixels.
function Test-XmbRegion([int]$Other, [int]$Left, [int]$Top, [int]$Right, [int]$Bottom, [int]$Minimum) {
    $first=[System.Drawing.Bitmap]::new((Join-Path $Folder '95-float.png'))
    $second=[System.Drawing.Bitmap]::new((Join-Path $Folder "$Other-float.png"))
    try {
        $changed=0
        for ($y=0; $y -lt $first.Height; ++$y) {
            for ($x=0; $x -lt $first.Width; ++$x) {
                if ($first.GetPixel($x,$y).ToArgb() -eq $second.GetPixel($x,$y).ToArgb()) {continue}
                if ($x -lt $Left -or $x -gt $Right -or $y -lt $Top -or $y -gt $Bottom) {
                    throw "Unexpected change in $Other-float at ($x,$y)"
                }
                ++$changed
            }
        }
        if ($changed -lt $Minimum) {throw "Only $changed pixels changed in $Other-float"}
    } finally { $first.Dispose(); $second.Dispose() }
}
Test-XmbRegion 96 30 21 101 94 1400    # angle only
Test-XmbRegion 97 431 30 505 85 150    # palette only
Test-XmbRegion 98 431 30 505 85 250    # next waveform phase only
foreach ($n in 103,105,107) {
    if ((Get-FileHash (Join-Path $Folder "$n-float.png")).Hash -ne
        (Get-FileHash (Join-Path $Folder "$($n+1)-float.png")).Hash) {
        throw "Disabled rotation, pause or bottom capsule moved in scene $n"
    }
}
Write-Host "$($shots.Count) fresh images, 29 scenes, 8 lyric effects, viewport sizes, transparent corners and isolated disc/wave changes passed."
