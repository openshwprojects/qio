<#
.SYNOPSIS
Test the production Windows console batching functions against a hidden native edit control.
.DESCRIPTION
Requires Visual C++ 2008 and its Windows SDK. Extracts the actual functions from
code/sys/sys_win32_con.cpp, then builds and runs the adjacent C++ test fixture.
Build outputs and compiler temporary files stay under build/tests/console-batching.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-console-batching.ps1
#>
[CmdletBinding()]
param([string]$Vs2008Root)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\console-batching'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$sourceFile = Join-Path $repoRoot 'code\sys\sys_win32_con.cpp'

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
# Mask comments and literals while preserving character positions for brace matching.
$nonCodePattern = @'
(?s)/\*.*?\*/|//[^\r\n]*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'
'@
$maskedSource = [regex]::Replace($source, $nonCodePattern, [Text.RegularExpressions.MatchEvaluator]{
    param($match)
    return ' ' * $match.Length
})
function Get-ConsoleFunction([string]$Name) {
    $pattern = '(?m)^\s*(?:static\s+)?(?:bool|void)\s+' + [regex]::Escape($Name) + '\s*\([^;{}]*\)\s*\{'
    $matches = [regex]::Matches($maskedSource, $pattern)
    if ($matches.Count -ne 1) { throw "Expected one implementation of $Name; found $($matches.Count)." }
    $functionMatch = $matches[0]
    $depth = 0
    for ($position = $functionMatch.Index + $functionMatch.Length - 1; $position -lt $maskedSource.Length; $position++) {
        if ($maskedSource[$position] -eq '{') { $depth++ }
        if ($maskedSource[$position] -eq '}') {
            $depth--
            if ($depth -eq 0) {
                return $source.Substring($functionMatch.Index, $position + 1 - $functionMatch.Index)
            }
        }
    }
    throw "Unclosed function body: $Name"
}
function Get-Definition([string]$Text, [string]$Name) {
    $definition = [regex]::Match($Text, '(?m)^#define\s+' + [regex]::Escape($Name) + '(?=\s|\()[^\r\n]+')
    if (-not $definition.Success) { throw "Missing production definition: $Name" }
    return $definition.Value
}

$constants = @(
    Get-Definition ([IO.File]::ReadAllText((Join-Path $repoRoot 'code\sys\sys_win32.h'))) 'BUFFER_CONSOLE_SIZE'
    Get-Definition $source 'SYSCON_TEXT_LIMIT'
    Get-Definition $source 'SYSCON_FLUSH_INTERVAL'
    Get-Definition $source 'SYSCON_FLUSH_TIMER'
    Get-Definition ([IO.File]::ReadAllText((Join-Path $repoRoot 'code\shared\colorTable.h'))) 'Q_COLOR_ESCAPE'
    Get-Definition ([IO.File]::ReadAllText((Join-Path $repoRoot 'code\shared\colorTable.h'))) 'Q_IsColorString'
) -join "`r`n"
$implementation = @(
    'Conbuf_IsVisible', 'Conbuf_StopFlushTimer', 'Conbuf_Flush', 'Conbuf_Clear', 'Conbuf_AppendText'
    ) | ForEach-Object { Get-ConsoleFunction $_ }
$fixture = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'console-batching-test.cpp'))
$fixture = $fixture.Replace('// QIO_CONSOLE_CONSTANTS', $constants)
$fixture = $fixture.Replace('// QIO_CONSOLE_IMPLEMENTATION', ($implementation -join "`r`n`r`n"))

New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$generatedSource = Join-Path $buildDirectory 'console-batching-test.cpp'
$testExecutable = Join-Path $buildDirectory 'console-batching-test.exe'
$objectFile = Join-Path $buildDirectory 'console-batching-test.obj'
$commandFile = Join-Path $buildDirectory 'build-and-test.cmd'
[IO.File]::WriteAllText($generatedSource, $fixture, [Text.Encoding]::ASCII)
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cl /nologo /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /Fe"{0}" /Fo"{1}" "{2}" user32.lib' -f $testExecutable, $objectFile, $generatedSource)
    'if errorlevel 1 exit /b %errorlevel%'
    ('"{0}"' -f $testExecutable)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
Write-Host "Testing production console functions from: $sourceFile"
Write-Host "Build artifacts: $buildDirectory"
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
exit $LASTEXITCODE
