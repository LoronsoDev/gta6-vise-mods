# Packs the release zips from build\ into dist\. Run by build.cmd.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force $dist | Out-Null

function Get-Version([string]$cpp) {
    $m = Select-String -Path $cpp -Pattern 'kVer\[\] = "([0-9.]+)"' | Select-Object -First 1
    if (-not $m) { throw "no version in $cpp" }
    $m.Matches[0].Groups[1].Value
}
$aiVer = Get-Version (Join-Path $root 'AutoIndicators\AutoIndicators.cpp')
$rvVer = Get-Version (Join-Path $root 'RadioVolume\RadioVolume.cpp')
$rdVer = Get-Version (Join-Path $root 'RealisticDamage\RealisticDamage.cpp')
$ilVer = Get-Version (Join-Path $root 'ImmersiveLights\ImmersiveLights.cpp')
# the release version: the newest "## X.Y.Z" in CHANGELOG.md
$relLine = Select-String -Path (Join-Path $root 'CHANGELOG.md') -Pattern '^## ([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
if (-not $relLine) { throw "no '## X.Y.Z' section in CHANGELOG.md" }
$relVer = $relLine.Matches[0].Groups[1].Value

function New-Package([string]$name, [hashtable]$files) {
    $stage = Join-Path $root "build\stage-$name"
    if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
    foreach ($dest in $files.Keys) {
        $target = Join-Path $stage $dest
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        Copy-Item (Join-Path $root $files[$dest]) $target
    }
    $zip = Join-Path $dist "$name.zip"
    if (Test-Path $zip) { Remove-Item $zip -Force }
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
    Write-Host "  $zip"
}

$docs = @{ 'README.md' = 'README.md'; 'LICENSE.txt' = 'LICENSE'; 'THIRD-PARTY-NOTICES.md' = 'THIRD-PARTY-NOTICES.md'; 'CHANGELOG.md' = 'CHANGELOG.md' }
$ai = @{ 'plugins\AutoIndicators.asi' = 'build\AutoIndicators.asi' }
$rv = @{ 'plugins\RadioVolume.asi' = 'build\RadioVolume.asi'; 'scripts\radio_volume_ui.luau' = 'RadioVolume\radio_volume_ui.luau' }
$rd = @{ 'plugins\RealisticDamage.asi' = 'build\RealisticDamage.asi' }
$il = @{ 'plugins\ImmersiveLights.asi' = 'build\ImmersiveLights.asi' }

New-Package "LoronsoDev-AutoIndicators-$aiVer" ($ai + $docs)
New-Package "LoronsoDev-RadioVolume-$rvVer" ($rv + $docs)
New-Package "LoronsoDev-RealisticDamage-$rdVer" ($rd + $docs)
New-Package "LoronsoDev-ImmersiveLights-$ilVer" ($il + $docs)
New-Package "LoronsoDev-GTA6-mods-$relVer" ($ai + $rv + $rd + $il + $docs)
