<#
.SYNOPSIS
Test production loading-screen coalescing with deterministic rendering and time.
.DESCRIPTION
Requires Visual C++ 2008. Extracts clLoadingScreenMgrIMPL_c from the production
source and compiles it with the real string classes and loading-screen API.
Build outputs and compiler temporary files stay under build/tests/loading-screen.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-loading-screen.ps1
#>
[CmdletBinding()]
param([string]$Vs2008Root)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\loading-screen'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$sourceFile = Join-Path $repoRoot 'code\client\cl_loadingScreenMgr.cpp'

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

$source = [IO.File]::ReadAllText($sourceFile)
# Preserve character positions while masking comments and literals for brace matching.
$nonCodePattern = @'
(?s)/\*.*?\*/|//[^\r\n]*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'
'@
$maskedSource = [regex]::Replace($source, $nonCodePattern, [Text.RegularExpressions.MatchEvaluator]{
    param($match)
    return ' ' * $match.Length
})
$classMatches = [regex]::Matches($maskedSource, '\bclass\s+clLoadingScreenMgrIMPL_c\s*:\s*public\s+loadingScreenMgrAPI_i\s*\{')
if ($classMatches.Count -ne 1) { throw "Expected one production loading-screen class; found $($classMatches.Count)." }
$classMatch = $classMatches[0]
$implementation = $null
$depth = 0
for ($position = $classMatch.Index + $classMatch.Length - 1; $position -lt $maskedSource.Length; $position++) {
    if ($maskedSource[$position] -eq '{') { $depth++ }
    if ($maskedSource[$position] -eq '}') {
        $depth--
        if ($depth -eq 0) {
            $implementation = $source.Substring($classMatch.Index, $position + 1 - $classMatch.Index) + ';'
            break
        }
    }
}
if (-not $implementation) { throw 'Unclosed production loading-screen class.' }
function Get-Definition([string]$Text, [string]$Name) {
    $definition = [regex]::Match($Text, '(?m)^#define\s+' + [regex]::Escape($Name) + '\s+[^\r\n]+')
    if (-not $definition.Success) { throw "Missing production definition: $Name" }
    return $definition.Value
}
$constants = @(
    Get-Definition $source 'LOADINGSCREEN_REDRAW_INTERVAL'
    Get-Definition ([IO.File]::ReadAllText((Join-Path $repoRoot 'code\client\client.h'))) 'SMALLCHAR_HEIGHT'
    Get-Definition ([IO.File]::ReadAllText((Join-Path $repoRoot 'code\common\common.h'))) 'MAXPRINTMSG'
) -join "`r`n"
$fixture = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'loading-screen-test.cpp'))
$fixture = $fixture.Replace('// QIO_LOADING_SCREEN_CONSTANTS', $constants)
$fixture = $fixture.Replace('// QIO_LOADING_SCREEN_IMPLEMENTATION', $implementation)

New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$generatedSource = Join-Path $buildDirectory 'loading-screen-test.cpp'
$testExecutable = Join-Path $buildDirectory 'loading-screen-test.exe'
$objectFile = Join-Path $buildDirectory 'loading-screen-test.obj'
$includeDirectory = Join-Path $repoRoot 'code'
$commandFile = Join-Path $buildDirectory 'build-and-test.cmd'
[IO.File]::WriteAllText($generatedSource, $fixture, [Text.Encoding]::ASCII)
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cl /nologo /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /I"{0}" /Fe"{1}" /Fo"{2}" "{3}"' -f $includeDirectory, $testExecutable, $objectFile, $generatedSource)
    'if errorlevel 1 exit /b %errorlevel%'
    ('"{0}"' -f $testExecutable)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
Write-Host "Testing production loading-screen class from: $sourceFile"
Write-Host "Build artifacts: $buildDirectory"
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
exit $LASTEXITCODE
