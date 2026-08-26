# Removes TobiiCamera: unregisters the media source, deletes the install
# directory and clears the per-user settings.
#
# Copyright (c) MakeDecisionWorth and Claude Opus 5.
[CmdletBinding()]
param([switch]$KeepSettings)

$ErrorActionPreference = 'Stop'

$isAdmin = ([Security.Principal.WindowsPrincipal] `
    [Security.Principal.WindowsIdentity]::GetCurrent()
).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($KeepSettings) { $arguments += '-KeepSettings' }
    Start-Process powershell -ArgumentList $arguments -Verb RunAs -Wait
    return
}

Get-Process -Name 'TobiiCamera' -ErrorAction SilentlyContinue | ForEach-Object {
    $_.CloseMainWindow() | Out-Null
    Start-Sleep -Milliseconds 300
    if (-not $_.HasExited) { $_.Kill() }
}

$target = Join-Path $env:ProgramFiles 'TobiiCamera'
$dll = Join-Path $target 'TobiiCameraSource.dll'
if (Test-Path $dll) {
    Start-Process regsvr32.exe -ArgumentList '/u', '/s', "`"$dll`"" -Wait | Out-Null
}

# Belt and braces: drop the class registration even if the DLL was already gone.
Remove-Item 'HKLM:\SOFTWARE\Classes\CLSID\{C3DEF3B6-F887-44A9-BFEE-979E6EABB3E6}' `
    -Recurse -Force -ErrorAction SilentlyContinue

foreach ($attempt in 1..10) {
    try {
        if (Test-Path $target) { Remove-Item $target -Recurse -Force }
        break
    } catch {
        if ($attempt -eq 10) { Write-Warning "could not delete $target - reboot and retry." }
        Start-Sleep -Milliseconds 500
    }
}

if (-not $KeepSettings) {
    Remove-Item 'HKCU:\Software\TobiiCamera' -Recurse -Force -ErrorAction SilentlyContinue
    Remove-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' `
        -Name 'TobiiCamera' -ErrorAction SilentlyContinue
}

Write-Host 'TobiiCamera removed.' -ForegroundColor Green
