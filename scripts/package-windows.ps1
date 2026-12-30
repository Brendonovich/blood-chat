param(
    [string]$Blood = "C:\blood-toolchain\blood.exe",
    [string]$Out = "",
    [string]$Iscc = "",
    [switch]$SkipBuild,
    [switch]$SkipInstaller
)
$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $Root
if (-not $Out) { $Out = Join-Path $Root "dist" }
New-Item -ItemType Directory -Force -Path $Out | Out-Null

$plist = Get-Content -Raw (Join-Path $Root "resources\Info.plist")
$versionMatch = [regex]::Match($plist, '<key>CFBundleShortVersionString</key>\s*<string>([^<]+)</string>')
if (-not $versionMatch.Success) { throw "Could not read version from resources/Info.plist" }
$version = $versionMatch.Groups[1].Value
$numericMatch = [regex]::Match($version, '^\d+(\.\d+)*')
if (-not $numericMatch.Success) { throw "Version is not numeric: $version" }
$numeric = $numericMatch.Value
while (($numeric.Split('.')).Count -lt 4) { $numeric += ".0" }

$appDir = Join-Path $Out "Blood Chat"
if (-not $SkipBuild) {
    if (-not (Test-Path $Blood)) { throw "Blood compiler not found: $Blood" }
    if (Test-Path $appDir) { Remove-Item -Recurse -Force $appDir }
    New-Item -ItemType Directory -Force -Path (Join-Path $appDir "fonts") | Out-Null
    & $Blood build blood_chat.main --release -o (Join-Path $appDir "blood-chat.exe")
    if ($LASTEXITCODE -ne 0) { throw "blood build failed with exit code $LASTEXITCODE" }
    Copy-Item (Join-Path $Root "resources\fonts\*") (Join-Path $appDir "fonts") -Recurse -Force
    Copy-Item (Join-Path $Root "LICENSE"), (Join-Path $Root "README.md") $appDir -Force
}
if (-not (Test-Path (Join-Path $appDir "blood-chat.exe"))) { throw "blood-chat.exe missing from $appDir" }

$zip = Join-Path $Out "Blood-Chat-$version-windows-x64.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $appDir -DestinationPath $zip -Force

if (-not $SkipInstaller) {
    function Find-Iscc {
        foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles, (Join-Path $env:LOCALAPPDATA "Programs"))) {
            if (-not $base) { continue }
            $candidate = Join-Path $base "Inno Setup 6\ISCC.exe"
            if (Test-Path $candidate) { return $candidate }
        }
        $cmd = Get-Command iscc.exe -ErrorAction SilentlyContinue
        if ($cmd) { return $cmd.Source }
        return $null
    }
    if (-not $Iscc) { $Iscc = Find-Iscc }
    if (-not $Iscc -and (Get-Command choco.exe -ErrorAction SilentlyContinue)) {
        Write-Host "Inno Setup not found; installing with Chocolatey"
        & choco install innosetup --no-progress -y
        if ($LASTEXITCODE -ne 0) { throw "choco install innosetup failed with exit code $LASTEXITCODE" }
        $Iscc = Find-Iscc
    }
    if (-not $Iscc -or -not (Test-Path $Iscc)) {
        throw "Inno Setup compiler (ISCC.exe) not found. Install Inno Setup 6 or pass -Iscc."
    }
    & $Iscc "/DAppVersion=$version" "/DVersionNumeric=$numeric" "/DSourceDir=$appDir" "/DOutputDir=$Out" (Join-Path $Root "resources\windows\blood-chat.iss")
    if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }
}

Write-Host "Windows packages in ${Out}:"
Get-ChildItem $Out -Filter "Blood-Chat-*-windows-x64*" | ForEach-Object { Write-Host "  $($_.Name)" }
