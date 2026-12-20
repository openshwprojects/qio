<#
.SYNOPSIS
Build the pinned x86 DevIL runtime and its static codec dependencies.
.DESCRIPTION
Requires Visual Studio 2022 C++ tools, a Windows SDK, CMake 3.20-3.x,
Git, and Windows tar. Downloads are checked against the source manifest.
All downloads, sources, temporary files, logs, and outputs stay in BuildDirectory.
This command does not install the DLL into game/.
.EXAMPLE
& scripts/build-modern-devil.ps1
.EXAMPLE
& scripts/build-modern-devil.ps1 -ArchiveDirectory W:\source-archives -PrepareOnly
#>
[CmdletBinding()]
param(
    [string]$BuildDirectory,
    [string]$ArchiveDirectory,
    [string]$VsRoot,
    [string]$CMakePath,
    [string]$NinjaPath,
    [switch]$PrepareOnly
)
$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$recipe = Join-Path $repoRoot 'code\external\il-1.8.0-x86\modern-build'
if (-not $BuildDirectory) { $BuildDirectory = Join-Path $repoRoot 'build\devil-modern' }
$BuildDirectory = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory))
$prepareOptions = @{ BuildDirectory = $BuildDirectory }
if ($ArchiveDirectory) { $prepareOptions.ArchiveDirectory = (Resolve-Path -LiteralPath $ArchiveDirectory).Path }
& (Join-Path $recipe 'prepare-sources.ps1') @prepareOptions
if ($PrepareOnly) { return }

if (-not $VsRoot) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $VsRoot = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
    if (-not $VsRoot) { throw 'Visual Studio 2022 C++ tools were not found. Specify -VsRoot.' }
}
$VsRoot = (Resolve-Path -LiteralPath $VsRoot).Path
$vcvars = Join-Path $VsRoot 'VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw "Missing Visual C++ environment script: $vcvars" }
if (-not $CMakePath) {
    $cmakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($cmakeCommand) { $CMakePath = $cmakeCommand.Source }
    else {
        $CMakePath = Join-Path $VsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    }
}
$CMakePath = (Resolve-Path -LiteralPath $CMakePath).Path
$cmakeVersionText = & $CMakePath --version
if ($LASTEXITCODE -or $cmakeVersionText[0] -notmatch '^cmake version (\d+\.\d+\.\d+)') {
    throw "Cannot determine CMake version: $CMakePath"
}
$cmakeVersion = [version]$Matches[1]
if ($cmakeVersion -lt [version]'3.20.0' -or $cmakeVersion.Major -ne 3) {
    throw 'This recipe requires CMake 3.20-3.x; it was validated with 3.27.2.'
}
if (-not $NinjaPath) {
    $bundledNinja = Join-Path $VsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
    if (Test-Path -LiteralPath $bundledNinja) { $NinjaPath = $bundledNinja }
}
if ($NinjaPath) { $NinjaPath = (Resolve-Path -LiteralPath $NinjaPath).Path }
foreach ($path in @($repoRoot, $BuildDirectory, $VsRoot, $CMakePath, $NinjaPath)) {
    if ($path -match '[%"\r\n]') { throw 'Build paths must not contain percent signs, quotes, or newlines.' }
}
$temporaryDirectory = Join-Path $BuildDirectory 'tmp'
New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$commandFile = Join-Path $BuildDirectory 'build-x86.cmd'
$buildCommand = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "{0}" -BuildDirectory "{1}" -CMakePath "{2}"' -f (Join-Path $recipe 'build.ps1'), $BuildDirectory, $CMakePath
if ($NinjaPath) { $buildCommand += ' -NinjaPath "{0}"' -f $NinjaPath }
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}" x86' -f $vcvars)
    'if errorlevel 1 exit /b %errorlevel%'
    $buildCommand
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
if ($LASTEXITCODE) { throw "DevIL build failed with exit code $LASTEXITCODE. Inspect $BuildDirectory\logs." }
