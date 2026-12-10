<#
.SYNOPSIS
    Restores the original Hotkey OSD Driver UI from OSDRC.bak.
#>
param(
    [string]$TargetRoot = "C:\Program Files (x86)\Hotkey OSD Driver"
)

$ErrorActionPreference = "Stop"

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process powershell.exe -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -TargetRoot `"$TargetRoot`""
    exit
}

$targetOsrc = Join-Path $TargetRoot "OSDRC"
$backupOsrc = Join-Path $TargetRoot "OSDRC.bak"

if (-not (Test-Path $backupOsrc)) {
    throw "Backup folder not found at $backupOsrc"
}

Write-Host "Restoring original OSDRC from $backupOsrc..." -ForegroundColor Cyan
Copy-Item -Path (Join-Path $backupOsrc "*") -Destination $targetOsrc -Force

$proc = Get-Process -Name "HotKeyOSD" -ErrorAction SilentlyContinue
if ($proc) {
    $exePath = $proc.Path
    Stop-Process -Name "HotKeyOSD" -Force
    Start-Sleep -Milliseconds 400
    if ($exePath -and (Test-Path $exePath)) {
        Start-Process -FilePath $exePath
    }
}

Write-Host "Original Hotkey OSD Driver UI restored." -ForegroundColor Green
Pause
