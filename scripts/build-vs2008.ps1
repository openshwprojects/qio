<#
.SYNOPSIS
Build the Qio multi-backend runtime (GL, DX9, DX10, DX11, Vulkan, Metal, NULL) and Bullet physics using the Visual Studio 2008 projects.
.DESCRIPTION
Requires Visual C++ 2008 and Windows SDK v7.1. Builds game/qio.exe and the runtime
DLLs in game/system. Close Qio before building so those files can be replaced.
Only the optional MFC editor and ODE physics module are excluded. The original solution
is unchanged; the generated solution, command file, and logs go in build/vs2008.
.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1
.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1 -Configuration Debug -Jobs 2
.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts/build-vs2008.ps1 -PrepareOnly
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [ValidateRange(1, 64)]
    [int]$Jobs = 4,
    [string]$Vs2008Root,
    [switch]$PrepareOnly
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$sourceSolution = Join-Path $repoRoot 'misc\msvc\qio.sln'
$sourceDirectory = Split-Path -Parent $sourceSolution
$buildDirectory = Join-Path $repoRoot 'build\vs2008'
$runtimeSolution = Join-Path $buildDirectory 'qio-runtime.sln'
$commandFile = Join-Path $buildDirectory 'build-runtime.cmd'
$logFile = Join-Path $buildDirectory ("runtime-{0}.log" -f $Configuration.ToLowerInvariant())
$temporaryDirectory = Join-Path $buildDirectory 'tmp'

if (-not $Vs2008Root) {
    if ($env:VS90COMNTOOLS) {
        $Vs2008Root = [IO.Path]::GetFullPath((Join-Path $env:VS90COMNTOOLS '..\..'))
    } else {
        $programFilesDirectory = ${env:ProgramFiles(x86)}
        if (-not $programFilesDirectory) { $programFilesDirectory = $env:ProgramFiles }
        $Vs2008Root = Join-Path $programFilesDirectory 'Microsoft Visual Studio 9.0'
    }
}
$Vs2008Root = [IO.Path]::GetFullPath($Vs2008Root)
$environmentScript = Join-Path $Vs2008Root 'Common7\Tools\vsvars32.bat'
$builder = Join-Path $Vs2008Root 'VC\vcpackages\vcbuild.exe'
foreach ($requiredFile in @($sourceSolution, $environmentScript, $builder)) {
    if (-not (Test-Path -LiteralPath $requiredFile -PathType Leaf)) {
        throw "Required file missing: $requiredFile. Use -Vs2008Root to select Visual Studio 2008."
    }
}
# Percent signs would be expanded by cmd.exe, including its CALL command.
foreach ($commandPath in @($repoRoot, $Vs2008Root)) {
    if ($commandPath -match '[%"\r\n]') {
        throw 'Build paths must not contain percent signs, quotes, or newlines.'
    }
}

$excludedNames = @('editor', 'gphysics_ode')
$excludedGuids = @{}
$solutionLines = Get-Content -LiteralPath $sourceSolution
$projectPattern = '^(Project\("[^"]+"\) = "([^"]+)", ")([^"]+)(", "({[^}]+})")$'
$solutionDirectoryUri = [Uri]($buildDirectory + [IO.Path]::DirectorySeparatorChar)
$projectLines = foreach ($line in $solutionLines) {
    if ($line -match $projectPattern) {
        $prefix, $name, $relativePath, $suffix, $guid = $Matches[1], $Matches[2], $Matches[3], $Matches[4], $Matches[5]
        $projectPath = [IO.Path]::GetFullPath((Join-Path $sourceDirectory $relativePath))
        if (-not (Test-Path -LiteralPath $projectPath -PathType Leaf)) {
            throw "Project file missing: $projectPath"
        }
        if ($name -in $excludedNames) { $excludedGuids[$guid] = $true }
        # VCBuild 2008 treats even absolute solution project paths as relative.
        $solutionProjectPath = [Uri]::UnescapeDataString($solutionDirectoryUri.MakeRelativeUri([Uri]$projectPath).ToString()).Replace('/', '\')
        "$prefix$solutionProjectPath$suffix"
    } else {
        $line
    }
}
if ($excludedGuids.Count -ne $excludedNames.Count) {
    throw 'The original solution does not contain all expected optional projects.'
}
$runtimeLines = foreach ($line in $projectLines) {
    if ($line -match '^\s*({[^}]+})\..*\.Build\.0\s*=' -and $excludedGuids.ContainsKey($Matches[1])) {
        continue
    }
    $line
}

New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null
New-Item -ItemType Directory -Path $temporaryDirectory -Force | Out-Null
Set-Content -LiteralPath $runtimeSolution -Value $runtimeLines -Encoding UTF8
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('"{0}" /nologo /nocolor /M{1} /logfile:"{2}" "{3}" "{4}|Win32"' -f $builder, $Jobs, $logFile, $runtimeSolution, $Configuration)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
Write-Host "Runtime solution: $runtimeSolution"
Write-Host "Build log: $logFile"
if ($PrepareOnly) { return }

Push-Location -LiteralPath $sourceDirectory
try {
    & $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
    $buildExitCode = $LASTEXITCODE
} finally {
    Pop-Location
}
exit $buildExitCode
