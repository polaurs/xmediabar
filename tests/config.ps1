$ErrorActionPreference='Stop'
. ./tools/Build-Config.ps1
$file=Join-Path $pwd 'build/fixtures/test-version.h'
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $file))
Write-XmbConfig '0.1.0-dev' '' $file
if((Get-Content -Raw $file) -notmatch 'XMB_RELEASE_HOST L""'){throw "Offline build configured an update host"}
Write-XmbConfig '0.1.13-beta' 'github' $file
$github = Get-Content -Raw $file
if($github -cnotmatch 'XMB_GITHUB_RELEASES 1' -or $github -cnotmatch 'XMB_RELEASE_HOST L"api\.github\.com"' -or
    $github -cnotmatch 'XMB_VERSION_WORDS 0,1,13,0' -or $github -cnotmatch 'XMB_VERSION L"0\.1\.13-beta"'){throw 'Incorrect GitHub build'}
Write-XmbConfig '1.2.3' 'https://downloads.example.org/desktop/win-x64/' $file
if((Get-Content -Raw $file) -notmatch 'L"/desktop/win-x64"' -or (Get-Content -Raw $file) -notmatch 'XMB_GITHUB_RELEASES 0'){throw 'Bad update path'}
foreach($uri in 'http://downloads.example.org','https://example.org/path/../bad','https://example.org/query?x=2',
    'https://user@example.org','https://example.org:443','https://example.org/a#test','https://example.org/"','https://127.0.0.1') {
    $accepted=$true
    try{Write-XmbConfig '1.2.3' $uri $file}catch{$accepted=$false}
    if($accepted){throw "Invalid URL accepted ($uri)"}
}
foreach($ver in '0.1','v1.0.2','1.2.3_beta','1.2.100000','1.256.3','01.0.1','1.2.3-beta1','1.2.3-dev-beta','1.2.3-BETA') {
    $accepted=$true
    try{Write-XmbConfig $ver '' $file}catch{$accepted=$false}
    if($accepted){throw "Invalid release version ($ver)"}
}
Write-Host 'Release config: 20 checks, GitHub, offline, publisher URL and version constraints'
