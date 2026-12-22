# Makes dist\NAME-VERSION-win-x64-setup.exe from dist\NAME-VERSION-win-x64.zip, with Inno Setup's
# iscc (on a Windows machine; release.yml's windows-installer job).
#   packaging\windows\make-installer.ps1 -Version 0.1.0
param([Parameter(Mandatory = $true)][string]$Version)
$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$package = @{}
Get-Content (Join-Path $root "packaging\package.env") | Where-Object { $_ -match '^(\w+)=(.*)$' } |
    ForEach-Object { $package[$Matches[1]] = $Matches[2] }
$name = "$($package.NAME)-$Version-win-x64"
$unpacked = Join-Path $root "build\installer"
if (Test-Path $unpacked) { Remove-Item $unpacked -Recurse -Force }
Expand-Archive (Join-Path $root "dist\$name.zip") $unpacked

$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) { $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
if (-not (Test-Path $iscc)) { throw "Inno Setup 6 is not installed: https://jrsoftware.org/isdl.php" }

$env:VERDITE_VERSION = $Version
$env:VERDITE_NAME = $package.NAME
$env:VERDITE_INNO_APP_ID = $package.INNO_APP_ID
$env:VERDITE_INNO_PRIVILEGES = $package.INNO_PRIVILEGES
$env:VERDITE_STAGE = Join-Path $unpacked $name
$env:VERDITE_OUT = Join-Path $root "dist"
& $iscc /Q (Join-Path $PSScriptRoot "verdite2.iss")
if ($LASTEXITCODE) { throw "iscc failed" }
