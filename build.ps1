# Builds TobiiCamera.exe and TobiiCameraSource.dll into .\build.
#
# Copyright (c) MakeDecisionWorth and Claude Opus 5.
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$root  = $PSScriptRoot
$build = Join-Path $root 'build'

$vcvars = Get-ChildItem -Path @(
    "$env:ProgramFiles\Microsoft Visual Studio\2022",
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022"
) -Filter 'vcvars64.bat' -Recurse -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $vcvars) { throw 'vcvars64.bat not found - install the Visual Studio C++ workload.' }

New-Item -ItemType Directory -Force $build, "$build\obj", "$build\objapp" | Out-Null

$common = '/nologo /std:c++20 /utf-8 /EHsc /W3 /DUNICODE /D_UNICODE /DNOMINMAX'
$common += if ($Configuration -eq 'Release') { ' /O2 /DNDEBUG' } else { ' /Od /Zi' }

$sourceFiles = @(
    'src\source\dllmain.cpp', 'src\source\SourceActivate.cpp', 'src\source\MediaSource.cpp',
    'src\source\MediaStream.cpp', 'src\source\FrameRing.cpp'
) -join ' '

$appFiles = @(
    'src\app\main.cpp', 'src\app\Controller.cpp', 'src\app\Capture.cpp',
    'src\app\FrameConvert.cpp', 'src\app\FrameSender.cpp', 'src\app\Settings.cpp',
    'src\app\Strings.cpp', 'src\app\VirtualCamera.cpp'
) -join ' '

$dllCmd = "cl $common /Fo:build\obj\ /LD $sourceFiles /Fe:build\TobiiCameraSource.dll " +
          '/link /DEF:src\source\TobiiCameraSource.def ' +
          'mfplat.lib mf.lib mfuuid.lib ole32.lib oleaut32.lib runtimeobject.lib advapi32.lib user32.lib'

$appCmd = "cl $common /Fo:build\objapp\ $appFiles /Fe:build\TobiiCamera.exe " +
          '/link /SUBSYSTEM:WINDOWS ' +
          'mfplat.lib mf.lib mfuuid.lib mfsensorgroup.lib windowsapp.lib ole32.lib ' +
          'shell32.lib user32.lib gdi32.lib advapi32.lib'

foreach ($step in @(@{ Name = 'TobiiCameraSource.dll'; Cmd = $dllCmd },
                    @{ Name = 'TobiiCamera.exe';       Cmd = $appCmd })) {
    Write-Host "building $($step.Name)..."
    $output = cmd /c "`"$vcvars`" >nul && cd /d `"$root`" && $($step.Cmd) 2>&1"
    $failures = $output | Select-String -Pattern 'error [A-Z]+[0-9]+|fatal error'
    if ($failures) {
        $failures | ForEach-Object { Write-Host $_.Line -ForegroundColor Red }
        throw "$($step.Name) failed to build."
    }
}

# Translations are read from a lang directory beside the executable, so the
# build output has to mirror what install.ps1 lays down.
$langSource = Join-Path $root 'lang'
$langTarget = Join-Path $build 'lang'
if (Test-Path $langTarget) { Remove-Item $langTarget -Recurse -Force }
Copy-Item $langSource $langTarget -Recurse

Write-Host "`nbuilt:" -ForegroundColor Green
Get-ChildItem $build -Filter 'TobiiCamera*' -File |
    Where-Object Extension -in '.exe', '.dll' |
    ForEach-Object { "  $($_.Name)  $([math]::Round($_.Length / 1KB)) KB" }
