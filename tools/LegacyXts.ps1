# Bootstrap compilers predating local packages need relative module paths.
# Only the generated copy in build/ is changed. Derive each path from the
# same public exports as xtsc --locked. Never import a private backend.
function Get-XmbLegacyEntry([string]$Root,[string]$FrameRoot) {
    $manifest = Get-Content -LiteralPath "$FrameRoot/xts.json" -Raw | ConvertFrom-Json -AsHashtable
    $exports = $manifest.exports
    $sourceRoot = Join-Path $Root 'src'
    $target = Join-Path $Root 'build/legacy-xts'
    $pattern = '(?m)^(\s*import[^\r\n"]* from ")xframe/([^"]+)(";)'
    foreach ($source in Get-ChildItem -LiteralPath $sourceRoot -Recurse -File -Filter '*.xts') {
        $output = Join-Path $target ([IO.Path]::GetRelativePath($sourceRoot,$source.FullName))
        $folder = [IO.Path]::GetDirectoryName($output)
        [void][IO.Directory]::CreateDirectory($folder)
        $body = [IO.File]::ReadAllText($source.FullName)
        $compiled = [regex]::Replace($body,$pattern,[Text.RegularExpressions.MatchEvaluator]{
            param($match)
            $name = './' + $match.Groups[2].Value
            $export = $exports[$name]
            if (!$export -or !$export.EndsWith('.xts')) { throw "No XFrame export for $name" }
            $file = [IO.Path]::GetFullPath($export,$FrameRoot)
            if (!$file.StartsWith($FrameRoot+'\',[StringComparison]::OrdinalIgnoreCase) -or
                !(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Invalid XFrame export $export" }
            $relative = [IO.Path]::GetRelativePath($folder,$file).Replace('\','/')
            return $match.Groups[1].Value + $relative.Substring(0,$relative.Length-4) + $match.Groups[3].Value
        })
        [IO.File]::WriteAllText($output,$compiled)
    }
    return (Join-Path $target 'main.xts')
}
