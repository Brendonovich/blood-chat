param(
    [string]$Blood = "C:\blood-toolchain\blood.exe",
    [string]$BloodSrc = "$HOME\github.com\anomalyco\blood",
    [string]$QtSdk = "",
    [string]$Out = ""
)
$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $Root
if (-not $QtSdk) { $QtSdk = Join-Path $Root ".build\qt-win" }
if (-not $Out) { $Out = Join-Path $Root ".build\obs-win" }
if (-not (Test-Path $Blood)) { throw "Blood compiler not found: $Blood" }
if (-not (Test-Path (Join-Path $QtSdk "lib\cmake\Qt6\Qt6Config.cmake"))) {
    throw "Set QtSdk to the OBS Qt 6.8.3 x64 SDK: $QtSdk"
}
if (-not (Test-Path (Join-Path $BloodSrc ".git"))) { throw "Blood source checkout not found: $BloodSrc" }
$env:BLOOD = $Blood
$env:BLOOD_SRC = $BloodSrc

python obs/scripts/stage.py
if ($LASTEXITCODE -ne 0) { throw "stage.py failed" }
Push-Location .build/obs-work
try {
    & $Blood pkg lock
    if ($LASTEXITCODE -ne 0) { throw "blood pkg lock failed" }
    & $Blood check
    if ($LASTEXITCODE -ne 0) { throw "blood check failed" }
} finally {
    Pop-Location
}
python obs/scripts/archive.py --workspace .build/obs-work --package blood_chat --target windows-x64 --kind cdylib --out $Out
if ($LASTEXITCODE -ne 0) { throw "archive.py failed" }

New-Item -ItemType Directory -Force -Path (Join-Path $Out "assets\fonts") | Out-Null
Copy-Item (Join-Path $Root "resources\fonts\*") (Join-Path $Out "assets\fonts") -Force
cmake -S obs -B $Out -A x64 -DCMAKE_BUILD_TYPE=Release -DQT_SDK="$QtSdk" -DCMAKE_PREFIX_PATH="$QtSdk"
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
cmake --build $Out --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "cmake build failed" }

$pluginDir = Join-Path $Out "package\blood-chat\bin\64bit"
New-Item -ItemType Directory -Force -Path $pluginDir | Out-Null
Copy-Item (Join-Path $Out "libdock.dll") $pluginDir -Force
if (-not (Test-Path (Join-Path $pluginDir "blood-chat.dll"))) { throw "plugin DLL was not produced" }
$resources = Join-Path $Out "package\blood-chat\data"
& (Join-Path $Out "check_chat.exe") $resources --offline
if ($LASTEXITCODE -ne 0) { throw "Windows headless dock smoke failed" }
Write-Host "Built Windows OBS package at $(Join-Path $Out 'package\blood-chat')"
