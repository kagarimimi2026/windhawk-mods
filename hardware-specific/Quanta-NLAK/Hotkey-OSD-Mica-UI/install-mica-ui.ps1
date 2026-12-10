<#
.SYNOPSIS
    Installs the Windows 11 Mica UI assets into Hotkey OSD Driver.
.DESCRIPTION
    Backs up the original OSDRC folder to OSDRC.bak (if not already backed up),
    copies the generated Mica PNGs into C:\Program Files (x86)\Hotkey OSD Driver\OSDRC,
    and restarts HotKeyOSD.exe if it is currently running.
    Automatically requests Administrator elevation (UAC) when needed.
#>
param(
    [string]$TargetRoot = "C:\Program Files (x86)\Hotkey OSD Driver",
    [switch]$Transparent
)

$ErrorActionPreference = "Stop"

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "Requesting Administrator privileges to update Program Files (x86)..." -ForegroundColor Yellow
    $extra = if ($Transparent) { " -Transparent" } else { "" }
    Start-Process powershell.exe -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -TargetRoot `"$TargetRoot`"$extra"
    exit
}

$sourceFolderName = if ($Transparent) { "OSDRC-Transparent" } else { "OSDRC" }
$sourceOsrc = Join-Path $PSScriptRoot $sourceFolderName
$targetOsrc = Join-Path $TargetRoot "OSDRC"
$backupOsrc = Join-Path $TargetRoot "OSDRC.bak"

if (-not (Test-Path $sourceOsrc)) {
    throw "Source OSDRC folder not found: $sourceOsrc. Run generate-mica-osd.ps1 first."
}
if (-not (Test-Path $targetOsrc)) {
    throw "Target Hotkey OSD Driver OSDRC folder not found: $targetOsrc"
}

if (-not (Test-Path $backupOsrc)) {
    Write-Host "Backing up original OSDRC to $backupOsrc..." -ForegroundColor Cyan
    Copy-Item -Path $targetOsrc -Destination $backupOsrc -Recurse -Force
} else {
    Write-Host "Backup already exists at $backupOsrc (skipping backup)." -ForegroundColor DarkGray
}

Write-Host "Copying Windows 11 Mica UI assets to $targetOsrc..." -ForegroundColor Cyan
Copy-Item -Path (Join-Path $sourceOsrc "*") -Destination $targetOsrc -Force

# Restart HotKeyOSD.exe if running so changes take effect immediately
$proc = Get-Process -Name "HotKeyOSD" -ErrorAction SilentlyContinue
if ($proc) {
    $exePath = $proc.Path
    Write-Host "Restarting HotKeyOSD.exe..." -ForegroundColor Cyan
    Stop-Process -Name "HotKeyOSD" -Force
    Start-Sleep -Milliseconds 400
    if ($exePath -and (Test-Path $exePath)) {
        Start-Process -FilePath $exePath
    }
}

Write-Host "Done! Windows 11 Mica UI installed for Hotkey OSD Driver." -ForegroundColor Green
Pause
