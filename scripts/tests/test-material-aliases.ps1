<#
.SYNOPSIS
Test production material texture aliases and image scripts with test doubles.
.DESCRIPTION
Requires Visual C++ 2008. Includes code/materialSystem/mat_textures.cpp directly
and the image-script/parser implementation. Verifies filename aliases, wrap-mode
separation, retry, texture lifetime, parser consumption, and transformed pixels.
Build outputs and compiler temporary files stay under build/tests/material-aliases.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-material-aliases.ps1
#>
[CmdletBinding()]
param([string]$Vs2008Root)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\material-aliases'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$sourceFile = Join-Path $repoRoot 'code\materialSystem\mat_textures.cpp'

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
if (-not (Test-Path -LiteralPath $environmentScript -PathType Leaf)) {
    throw "Visual Studio environment script missing: $environmentScript. Use -Vs2008Root to select Visual Studio 2008."
}
foreach ($commandPath in @($repoRoot, $Vs2008Root)) {
    if ($commandPath -match '[%"\r\n]') {
        throw 'Build paths must not contain percent signs, quotes, or newlines.'
    }
}

New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$fixture = Join-Path $PSScriptRoot 'material-alias-test.cpp'
$includeDirectory = Join-Path $repoRoot 'code'
$testExecutable = Join-Path $buildDirectory 'material-alias-test.exe'
$objectFile = Join-Path $buildDirectory 'material-alias-test.obj'
$commandFile = Join-Path $buildDirectory 'build-and-test.cmd'
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cl /nologo /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /I"{0}" /Fe"{1}" /Fo"{2}" "{3}"' -f $includeDirectory, $testExecutable, $objectFile, $fixture)
    'if errorlevel 1 exit /b %errorlevel%'
    ('"{0}"' -f $testExecutable)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
Write-Host "Testing production texture registration from: $sourceFile"
Write-Host "Build artifacts: $buildDirectory"
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
exit $LASTEXITCODE
