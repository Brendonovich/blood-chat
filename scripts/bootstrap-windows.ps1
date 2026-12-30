param(
    [string]$Dest = "$env:RUNNER_TEMP\blood-toolchain-win",
    [string]$Version = "0.0.26",
    [string]$Rev = "8575dd9acb021f1af55cb6f0637362e851ce24da"
)
$ErrorActionPreference = "Stop"
$bloodExe = Join-Path $Dest "blood.exe"
if (Test-Path $bloodExe) {
    Write-Host "Blood toolchain already present at $Dest"
    exit 0
}
$root = Join-Path $env:RUNNER_TEMP "blood-bootstrap"
$seedDir = Join-Path $root "seed"
$srcDir = Join-Path $root "src"
$dbDir = Join-Path $root "db"
New-Item -ItemType Directory -Force -Path $root, $seedDir, $srcDir, $dbDir, $Dest | Out-Null
$seedZip = Join-Path $root "blood-seed.zip"
$seedUrl = "https://github.com/anomalyco/blood/releases/download/v$Version/blood-$Version-windows-x86_64.zip"
Write-Host "Downloading Blood seed $Version"
Invoke-WebRequest -Uri $seedUrl -OutFile $seedZip
Expand-Archive -Path $seedZip -DestinationPath $seedDir -Force
$srcTar = Join-Path $root "blood-src.tar.gz"
$srcUrl = "https://github.com/anomalyco/blood/archive/$Rev.tar.gz"
Write-Host "Downloading pinned Blood source $Rev"
Invoke-WebRequest -Uri $srcUrl -OutFile $srcTar
tar.exe -xzf $srcTar -C $srcDir --strip-components=1
if ($LASTEXITCODE -ne 0) { throw "Failed to extract Blood source" }
# Work around the pinned compiler's MSVC x86 C probe rejecting Clang's own
# intrin.h (__asm__ inline asm) when an external package includes windows.h.
$external = Join-Path $srcDir "compiler/emit/native/probe/external.blood"
$probeText = Get-Content -Raw $external
$oldProbe = 'tok == "__asm" || tok == "_asm" || tok == "asm" || tok == "__asm__"'
$newProbe = 'tok == "__blood_disable_asm_probe__"'
if (-not $probeText.Contains($oldProbe)) { throw "Blood source probe patch target not found" }
Set-Content -Path $external -Value $probeText.Replace($oldProbe, $newProbe) -NoNewline
# Clang's own intrin.h (included by Windows SDK headers on MSVC targets) uses
# GNU __asm__; skip appending -fno-gnu-inline-asm to external package C files.
$compile = Join-Path $srcDir "compiler/emit/native/compile.blood"
$compileText = Get-Content -Raw $compile
$oldCompile = "if !external { return out }"
$newCompile = "if external { return out }"
if (-not $compileText.Contains($oldCompile)) { throw "Blood source compile patch target not found" }
Set-Content -Path $compile -Value $compileText.Replace($oldCompile, $newCompile) -NoNewline
$seed = Get-ChildItem -Path $seedDir -Recurse -Filter "blood.exe" | Select-Object -First 1
if (-not $seed) { throw "blood.exe missing from seed archive" }
Push-Location $srcDir
try {
    Write-Host "Building pinned Blood compiler"
    & $seed.FullName build --dev blood.drive.main -o $bloodExe --db $dbDir
    if ($LASTEXITCODE -ne 0) { throw "Failed to build pinned Blood compiler" }
    Write-Host "Building pinned std-store"
    & $bloodExe build --std-store (Join-Path $Dest "std-store") --db $dbDir
    if ($LASTEXITCODE -ne 0) { throw "Failed to build pinned std-store" }
} finally {
    Pop-Location
}
if (-not (Test-Path $bloodExe)) { throw "Blood compiler was not produced" }
Write-Host "Installed Blood toolchain at $Dest"
