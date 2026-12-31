param(
    [string]$RepoRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$BuildDir = "",
    [string]$DistDir  = "",
    [string]$ViceHookBin = "",
    [switch]$SkipMirror
)

$ErrorActionPreference = "Stop"

if (-not $BuildDir)    { $BuildDir    = Join-Path $RepoRoot "build\Release" }
if (-not $DistDir)     { $DistDir     = Join-Path $RepoRoot "dist" }
if (-not $ViceHookBin) { $ViceHookBin = Join-Path $RepoRoot "third_party\vicehook\bin\ViceHook.dll" }

$asiPath      = Join-Path $BuildDir "VItch.asi"
$manifestPath = Join-Path $RepoRoot "VItch.manifest.ini"
$readmePath   = Join-Path $RepoRoot "README.md"

if (-not (Test-Path $asiPath)) {
    throw "Missing compiled binary: $asiPath"
}

New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

foreach ($legacy in @("VItch-Plugin-Only.zip", "VItch-Tequila-DropIn.zip")) {
    $p = Join-Path $DistDir $legacy
    if (Test-Path $p) { Remove-Item -Force $p }
}

$stage = Join-Path $DistDir "_stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path (Join-Path $stage "VItch") | Out-Null

if (-not (Test-Path $ViceHookBin)) {
    throw "Missing official ViceHook.dll at $ViceHookBin"
}
Copy-Item $ViceHookBin (Join-Path $stage "ViceHook.dll")
Copy-Item $asiPath (Join-Path $stage "VItch.asi")
Copy-Item $manifestPath (Join-Path $stage "VItch.manifest.ini")
Copy-Item $readmePath (Join-Path $stage "VItch\README.md")

$headerImg = Join-Path $RepoRoot "assets\VItch_header.png"
if (Test-Path $headerImg) { Copy-Item $headerImg (Join-Path $stage "VItch\VItch_header.png") }
$iconImg = Join-Path $RepoRoot "assets\VItch_icon.png"
if (Test-Path $iconImg) { Copy-Item $iconImg (Join-Path $stage "VItch\VItch_icon.png") }

$vrpfLoader = Join-Path $RepoRoot "third_party\vicehook\vicerpf\vicerpf_mods.dll"
if (Test-Path $vrpfLoader) { Copy-Item $vrpfLoader (Join-Path $stage "vicerpf_mods.dll") }

$luaEx = Join-Path $RepoRoot "examples\vitch-lua-extension"
if (Test-Path $luaEx) { Copy-Item -Recurse $luaEx (Join-Path $stage "VItch\lua-extension-example") }

$outZip = Join-Path $DistDir "VItch.zip"
if (Test-Path $outZip) { Remove-Item -Force $outZip }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $outZip -CompressionLevel Optimal
Remove-Item -Recurse -Force $stage

Write-Host "Packaged:"
Write-Host "  $outZip"

if (-not $SkipMirror) {
    $mirrorDir = "D:\bluegreen\VItchM"
    if (Test-Path $mirrorDir) { Remove-Item -Recurse -Force $mirrorDir }
    New-Item -ItemType Directory -Force -Path $mirrorDir | Out-Null
    Expand-Archive -Path $outZip -DestinationPath $mirrorDir -Force
    Write-Host "  $mirrorDir (extracted)"
}
