# Installs TobiiCamera and registers the virtual camera media source.
#
# Elevation is required exactly once: the Windows Camera Frame Server runs as
# LOCAL SERVICE and resolves the source through HKLM, so the DLL has to be
# registered machine-wide and placed somewhere that account can read.
#
# Copyright (c) MakeDecisionWorth and Claude Opus 5.
[CmdletBinding()]
param(
    [string]$BuildPath,
    [switch]$NoLaunch
)

$ErrorActionPreference = 'Stop'

# Resolved here rather than as a parameter default: Windows PowerShell 5.1 has
# not populated $PSScriptRoot yet while it evaluates those.
if (-not $BuildPath) { $BuildPath = Join-Path (Split-Path $PSScriptRoot -Parent) 'build' }

$isAdmin = ([Security.Principal.WindowsPrincipal] `
    [Security.Principal.WindowsIdentity]::GetCurrent()
).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"",
                   '-BuildPath', "`"$BuildPath`"")
    if ($NoLaunch) { $arguments += '-NoLaunch' }

    $elevated = Start-Process powershell -ArgumentList $arguments -Verb RunAs -Wait -PassThru
    if ($elevated.ExitCode -ne 0) {
        throw "the elevated step failed (exit code $($elevated.ExitCode)); its window shows the reason."
    }
    Write-Host 'installed.' -ForegroundColor Green
    return
}

try {
    $exe = Join-Path $BuildPath 'TobiiCamera.exe'
    $dll = Join-Path $BuildPath 'TobiiCameraSource.dll'
    foreach ($file in $exe, $dll) {
        if (-not (Test-Path $file)) { throw "missing $file - run build.ps1 first." }
    }

    $target = Join-Path $env:ProgramFiles 'TobiiCamera'

    Get-Process -Name 'TobiiCamera' -ErrorAction SilentlyContinue | ForEach-Object {
        $_.CloseMainWindow() | Out-Null
        Start-Sleep -Milliseconds 300
        if (-not $_.HasExited) { $_.Kill() }
    }

    New-Item -ItemType Directory -Force $target | Out-Null

    # Sweep images left behind by a previous upgrade, once nothing holds them.
    Get-ChildItem $target -Filter 'TobiiCameraSource.dll.old-*' -ErrorAction SilentlyContinue |
        ForEach-Object { Remove-Item $_.FullName -Force -ErrorAction SilentlyContinue }

    Copy-Item $exe $target -Force

    # Translations, read from beside the executable. Replaced wholesale so a
    # language dropped from the source tree does not linger.
    $langSource = Join-Path $BuildPath 'lang'
    if (Test-Path $langSource) {
        $langTarget = Join-Path $target 'lang'
        if (Test-Path $langTarget) { Remove-Item $langTarget -Recurse -Force }
        Copy-Item $langSource $langTarget -Recurse
    }

    $installedDll = Join-Path $target 'TobiiCameraSource.dll'
    try {
        Copy-Item $dll $installedDll -Force
    } catch {
        # The frame server (svchost) keeps the source loaded after the last
        # client disconnects, and a loaded image cannot be overwritten. It can
        # still be renamed, though, which frees the name for the new build; the
        # stale image unloads on its own and the sweep above removes it later.
        $retired = "$installedDll.old-$(Get-Date -Format 'yyyyMMddHHmmss')"
        try {
            Rename-Item $installedDll $retired -Force
            Copy-Item $dll $installedDll -Force
        } catch {
            throw ("could not replace $installedDll - it is loaded and could not be " +
                   'renamed. Close any app using a camera, then run this script again.')
        }
    }

    $registered = Start-Process regsvr32.exe -Wait -PassThru `
        -ArgumentList '/s', "`"$(Join-Path $target 'TobiiCameraSource.dll')`""
    if ($registered.ExitCode -ne 0) {
        throw "regsvr32 failed with exit code $($registered.ExitCode)."
    }

    # COM caches an in-process server per process, so the frame server keeps
    # serving the previous build until it recycles - an upgrade looks like it
    # did nothing without this. The service is on-demand and restarts itself.
    try {
        Restart-Service FrameServer -Force -ErrorAction Stop
    } catch {
        Write-Warning ('could not restart the Windows Camera Frame Server; ' +
                       'sign out and back in if the old version keeps running.')
    }

    Write-Host "installed to $target" -ForegroundColor Green

    if (-not $NoLaunch) {
        # Launched through explorer so it runs as the signed-in user, not as
        # administrator: the settings live in HKCU.
        Start-Process explorer.exe -ArgumentList (Join-Path $target 'TobiiCamera.exe')
        Write-Host 'TobiiCamera is running in the notification area.'
    }
} catch {
    Write-Host "install failed: $_" -ForegroundColor Red
    Start-Sleep -Seconds 8   # keep the elevated window readable before it closes
    exit 1
}

exit 0
