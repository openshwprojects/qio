<#
.SYNOPSIS
Test production PK3 indexing with generated stored/deflated archives.
.DESCRIPTION
Requires Visual C++ 2008. Extracts production index functions and uses the bundled
minizip, zlib, and unchanged checksum implementation. No installed game assets or
network access are needed. All generated files stay in build/tests/pk3-index.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-pk3-index.ps1
#>
[CmdletBinding()]
param([string]$Vs2008Root, [string]$IndexSource)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\pk3-index'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
if (-not $IndexSource) { $IndexSource = Join-Path $repoRoot 'code\common\files.cpp' }
$IndexSource = [IO.Path]::GetFullPath($IndexSource)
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
foreach ($commandPath in @($repoRoot, $Vs2008Root, $IndexSource)) {
    if ($commandPath -match '[%"\r\n]') { throw 'Build paths must not contain percent signs, quotes, or newlines.' }
}
$source = [IO.File]::ReadAllText($IndexSource)
$nonCodePattern = @'
(?s)/\*.*?\*/|//[^\r\n]*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'
'@
$maskedSource = [regex]::Replace($source, $nonCodePattern, [Text.RegularExpressions.MatchEvaluator]{
    param($match)
    return ' ' * $match.Length
})
function Get-IndexFunction([string]$Name) {
    $pattern = '(?m)^\s*static\s+(?:long|void|pack_t\s*\*)\s*' + [regex]::Escape($Name) + '\s*\([^;{}]*\)\s*\{'
    $matches = [regex]::Matches($maskedSource,$pattern)
    if ($matches.Count -ne 1) { throw "Expected one implementation of $Name; found $($matches.Count)." }
    $functionMatch = $matches[0]
    $depth = 0
    for ($position = $functionMatch.Index + $functionMatch.Length - 1; $position -lt $maskedSource.Length; $position++) {
        if ($maskedSource[$position] -eq '{') { $depth++ }
        if ($maskedSource[$position] -eq '}') {
            $depth--
            if ($depth -eq 0) { return $source.Substring($functionMatch.Index,$position + 1 - $functionMatch.Index) }
        }
    }
    throw "Unclosed function body: $Name"
}
function Get-NumericDefinition([string]$Text, [string]$Name) {
    $definition = [regex]::Match($Text,'(?m)^#define\s+' + [regex]::Escape($Name) + '\s+\d+[^\r\n]*')
    if (-not $definition.Success) { throw "Missing production numeric definition: $Name" }
    return $definition.Value
}
$commonHeader = [IO.File]::ReadAllText((Join-Path $repoRoot 'code\common\common.h'))
$constants = @(
    Get-NumericDefinition $source 'MAX_ZPATH'
    Get-NumericDefinition $source 'MAX_FILEHASH_SIZE'
    Get-NumericDefinition $commonHeader 'MAX_QPATH'
    Get-NumericDefinition $commonHeader 'MAX_OSPATH'
) -join "`r`n"
$types = [regex]::Match($source,'(?s)typedef struct fileInPack_s\s*\{.*?\}\s*fileInPack_t;\s*typedef struct\s*\{.*?\}\s*pack_t;')
if (-not $types.Success) { throw 'Production archive index types not found.' }
$checksum = [IO.File]::ReadAllText((Join-Path $repoRoot 'code\common\md4.cpp'))
$checksum = $checksum.Replace('#include "common.h"','')
$implementation = @('FS_HashFileName','FS_LoadZipFile','FS_FreePak') | ForEach-Object { Get-IndexFunction $_ }
$fixture = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'pk3-index-test.cpp'))
$fixture = $fixture.Replace('// QIO_PK3_CONSTANTS',$constants)
$fixture = $fixture.Replace('// QIO_PK3_TYPES',$types.Value)
$fixture = $fixture.Replace('// QIO_PK3_CHECKSUM',$checksum)
$fixture = $fixture.Replace('// QIO_PK3_IMPLEMENTATION',($implementation -join "`r`n`r`n"))
New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$generatedSource = Join-Path $buildDirectory 'pk3-index-test.cpp'
[IO.File]::WriteAllText($generatedSource,$fixture,[Text.Encoding]::ASCII)
$sourceFiles = @($generatedSource)
foreach ($relative in @('common\unzip.c','common\ioapi.c','external\zlib\inflate.c','external\zlib\inffast.c','external\zlib\inftrees.c','external\zlib\zutil.c','external\zlib\adler32.c','external\zlib\crc32.c')) {
    $sourceFiles += Join-Path (Join-Path $repoRoot 'code') $relative
}
$quotedSources = ($sourceFiles | ForEach-Object { '"{0}"' -f $_ }) -join ' '
$includeDirectory = Join-Path $repoRoot 'code'
$zlibDirectory = Join-Path $includeDirectory 'external\zlib'
$commandFile = Join-Path $buildDirectory 'build-and-test.cmd'
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cd /d "{0}"' -f $buildDirectory)
    ('cl /nologo /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /FIstdlib.h /FIstring.h /I"{0}" /I"{1}" /Fepk3-index-test.exe {2}' -f $includeDirectory,$zlibDirectory,$quotedSources)
    'if errorlevel 1 exit /b %errorlevel%'
    'pk3-index-test.exe'
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
Write-Host "Testing archive indexing from: $IndexSource"
Write-Host "Build artifacts: $buildDirectory"
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
exit $LASTEXITCODE
