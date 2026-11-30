# Builds the Microsoft Store package (dist\F1DockTimers-<version>.msix) from the app folder that
# packaging\build.ps1 makes (dist\F1DockTimers). The package is unsigned on purpose: Partner Center
# signs it when you submit it to the Store.
#
#   powershell -ExecutionPolicy Bypass -File packaging\build-msix.ps1 [-Build] [-SkipTests]
#
# -Build runs packaging\build.ps1 first. The identity values come from Partner Center > your app >
# Product management > Product identity. Defaults: F1DockTimers' own identity (Store ID
# 9PD3M7J1SF52). Not secret: every published package shows them.
param(
    [string]$IdentityName = "Kjerne.F1DockTimers",
    [string]$Publisher = "CN=728D8C06-835B-4ACC-9EF3-8AA40A08949B",
    [string]$PublisherDisplayName = "Kjerne",
    [string]$Version = "",
    [switch]$Build,
    [switch]$SkipTests
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if ($Build) {
    & (Join-Path $PSScriptRoot "build.ps1") -SkipTests:$SkipTests
    if (-not $?) { throw "build.ps1 failed" }
}

if (-not $Version) {
    $Version = (Select-String -Path CMakeLists.txt -Pattern 'project\(F1DockTimers VERSION ([0-9.]+)').Matches[0].Groups[1].Value
}
$msixVersion = "$Version.0"                     # the Store wants four parts, the last one 0

$app = Join-Path $root "dist\F1DockTimers"
$exe = Join-Path $app "F1DockTimers.exe"
if (-not (Test-Path $exe)) { throw "Run packaging\build.ps1 first (dist\F1DockTimers is missing)." }
# A stale app folder would ship the wrong version under the new package version.
$exeVersion = (Get-Item $exe).VersionInfo.ProductVersion
if ($exeVersion -and -not $exeVersion.StartsWith($Version)) {
    throw "dist\F1DockTimers is version $exeVersion, not ${Version}: run packaging\build.ps1 (or pass -Build)."
}

$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\makeappx.exe" -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $sdk) { throw "makeappx.exe not found: install the Windows 10/11 SDK." }

$stage = Join-Path $root "build\msix-stage"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null
Copy-Item "$app\*" $stage -Recurse
# Own folder: the app already has an "assets" folder, and Windows paths ignore case.
Copy-Item "packaging\store\Assets" (Join-Path $stage "StoreAssets") -Recurse

$manifest = Get-Content "packaging\store\AppxManifest.xml" -Raw
$manifest = $manifest.Replace('$(IdentityName)', $IdentityName).Replace('$(Publisher)', $Publisher)
$manifest = $manifest.Replace('$(PublisherDisplayName)', $PublisherDisplayName).Replace('$(Version)', $msixVersion)
Set-Content -Path (Join-Path $stage "AppxManifest.xml") -Value $manifest -Encoding utf8

$out = Join-Path $root "dist\F1DockTimers-$Version.msix"
& $sdk.FullName pack /o /d $stage /p $out
if ($LASTEXITCODE -ne 0) { throw "makeappx failed ($LASTEXITCODE)" }
Remove-Item $stage -Recurse -Force
Write-Host "Store package: dist\F1DockTimers-$Version.msix (upload it in Partner Center; the Store signs it)"
