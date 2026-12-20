<#
.SYNOPSIS
Compare two x86 DevIL DLLs against the same extracted game image fixtures.
.DESCRIPTION
Requires Visual C++ 2008. Each DLL is loaded by absolute path in its own process.
The engine's initialization, origin/type settings, bpp-based conversion, copy and
cleanup are reproduced. Full output bytes and dimensions/format/origin are checked.
Matching decode rejection is reported separately; at least one fixture must decode.
TGA coverage is supplemental: the engine currently uses its own TGA decoder.
Timing excludes DLL initialization, file reads, output writes and comparisons.
Timing includes an output vector allocation, copy, and decoder cleanup. Process
CPU times have the Windows GetProcessTimes resolution; use multiple iterations
for larger fixtures when assessing performance. All build output stays in build.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-devil-decoders.ps1 -BaselineDll build/old/DevIL.dll -CandidateDll build/new/DevIL.dll -FixtureDirectory build/devil-fixtures -Iterations 3
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BaselineDll,
    [Parameter(Mandatory = $true)][string]$CandidateDll,
    [Parameter(Mandatory = $true)][string]$FixtureDirectory,
    [ValidateRange(1, 50)][int]$Iterations = 1,
    [string[]]$Extensions = @('png', 'jpg', 'jpeg', 'tga', 'dds', 'bmp', 'jp2', 'tif', 'tiff', 'mng', 'jng'),
    [string]$Vs2008Root
)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\devil-decoders'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$BaselineDll = (Resolve-Path -LiteralPath $BaselineDll).Path
$CandidateDll = (Resolve-Path -LiteralPath $CandidateDll).Path
$FixtureDirectory = (Resolve-Path -LiteralPath $FixtureDirectory).Path
if (-not (Test-Path -LiteralPath $FixtureDirectory -PathType Container)) {
    throw "Fixture directory is not a directory: $FixtureDirectory"
}
foreach ($dll in @($BaselineDll, $CandidateDll)) {
    if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { throw "Not a DLL file: $dll" }
}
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
    if ($commandPath -match '[%"\r\n]') { throw 'Build paths must not contain percent signs, quotes, or newlines.' }
}
$supportedExtensions = @('png', 'jpg', 'jpeg', 'tga', 'dds', 'bmp', 'jp2', 'tif', 'tiff', 'mng', 'jng')
$selectedExtensions = @($Extensions | ForEach-Object { $_.TrimStart('.').ToLowerInvariant() })
foreach ($extension in $selectedExtensions) {
    if ($extension -notin $supportedExtensions) { throw "Unsupported fixture extension: $extension" }
}
$fixtures = @(Get-ChildItem -LiteralPath $FixtureDirectory -Recurse -File |
    Where-Object { $_.Extension.TrimStart('.').ToLowerInvariant() -in $selectedExtensions } |
    Sort-Object FullName)
if (-not $fixtures.Count) { throw "No supported image fixtures found in $FixtureDirectory" }

New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
$runDirectory = Join-Path $buildDirectory ('run-{0}-{1}' -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'), ([Guid]::NewGuid().ToString('N').Substring(0, 8)))
$baselineDirectory = Join-Path $runDirectory 'baseline'
$candidateDirectory = Join-Path $runDirectory 'candidate'
New-Item -ItemType Directory -Force -Path $baselineDirectory, $candidateDirectory | Out-Null
$manifest = Join-Path $runDirectory 'fixtures.txt'
$fixtures.FullName | Set-Content -LiteralPath $manifest -Encoding UTF8
$testExecutable = Join-Path $buildDirectory 'devil-decode-check.exe'
$objectFile = Join-Path $buildDirectory 'devil-decode-check.obj'
$sourceFile = Join-Path $PSScriptRoot 'devil-decode-check.cpp'
$includeDirectory = Join-Path $repoRoot 'code\external\il-1.8.0-x86\include'
$commandFile = Join-Path $buildDirectory 'build.cmd'
$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $temporaryDirectory)
    ('set "TMP={0}"' -f $temporaryDirectory)
    ('call "{0}"' -f $environmentScript)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cl /nologo /O2 /EHsc /MT /W3 /D_CRT_SECURE_NO_WARNINGS /I"{0}" /Fe"{1}" /Fo"{2}" "{3}"' -f $includeDirectory, $testExecutable, $objectFile, $sourceFile)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
& $env:ComSpec /d /s /c ('"{0}"' -f $commandFile)
if ($LASTEXITCODE) { throw "Harness build failed with exit code $LASTEXITCODE" }

Write-Host "Comparing $($fixtures.Count) fixtures; $Iterations decode(s) per fixture and DLL."
Write-Host "Results: $runDirectory"
& $testExecutable --decode $BaselineDll $manifest $baselineDirectory $Iterations
if ($LASTEXITCODE) { throw "Baseline decode failed with exit code $LASTEXITCODE. Results: $runDirectory" }
& $testExecutable --decode $CandidateDll $manifest $candidateDirectory $Iterations
if ($LASTEXITCODE) { throw "Candidate decode failed with exit code $LASTEXITCODE. Results: $runDirectory" }
$comparisonText = & $testExecutable --compare $baselineDirectory $candidateDirectory $fixtures.Count
if ($LASTEXITCODE) { throw "Pixel comparison failed with exit code $LASTEXITCODE" }
$comparisonText | Set-Content -LiteralPath (Join-Path $runDirectory 'pixel-comparison.csv') -Encoding ASCII
$comparisons = @($comparisonText | ConvertFrom-Csv)
$baseline = @(Import-Csv -LiteralPath (Join-Path $baselineDirectory 'metadata.csv'))
$candidate = @(Import-Csv -LiteralPath (Join-Path $candidateDirectory 'metadata.csv'))
if ($baseline.Count -ne $fixtures.Count -or $candidate.Count -ne $fixtures.Count -or $comparisons.Count -ne $fixtures.Count) {
    throw 'Decoder output row count did not match the fixture manifest.'
}
$results = for ($index = 0; $index -lt $fixtures.Count; $index++) {
    $metadataDifferences = @('status', 'width', 'height', 'output_format', 'output_type', 'origin', 'bytes') |
        Where-Object { $baseline[$index].$_ -ne $candidate[$index].$_ }
    [PSCustomObject]@{
        fixture = $fixtures[$index].FullName.Substring($FixtureDirectory.TrimEnd('\').Length + 1)
        extension = $fixtures[$index].Extension
        baseline_version = $baseline[$index].version
        candidate_version = $candidate[$index].version
        baseline_status = $baseline[$index].status
        candidate_status = $candidate[$index].status
        width = $baseline[$index].width
        height = $baseline[$index].height
        metadata_differences = ($metadataDifferences -join ',')
        different_bytes = [long]$comparisons[$index].different_bytes
        maximum_delta = [int]$comparisons[$index].maximum_delta
        first_difference = [int]$comparisons[$index].first_difference
        baseline_wall_ms = $baseline[$index].median_wall_ms
        candidate_wall_ms = $candidate[$index].median_wall_ms
        baseline_cpu_ms = $baseline[$index].median_cpu_ms
        candidate_cpu_ms = $candidate[$index].median_cpu_ms
        exact = (-not $metadataDifferences -and [long]$comparisons[$index].different_bytes -eq 0)
    }
}
$results | Export-Csv -LiteralPath (Join-Path $runDirectory 'results.csv') -NoTypeInformation
$results | Format-Table fixture, baseline_status, candidate_status, exact, different_bytes, maximum_delta, baseline_wall_ms, candidate_wall_ms -AutoSize
$decodedCount = @($results | Where-Object { $_.baseline_status -eq 'decoded' }).Count
if (-not $decodedCount) { throw "No fixture decoded successfully; results cannot validate image compatibility: $runDirectory" }
$failures = @($results | Where-Object { -not $_.exact })
if ($failures.Count) {
    throw "$($failures.Count) fixture(s) differed; inspect results.csv and metadata.csv in $runDirectory"
}
$rejectedCount = $fixtures.Count - $decodedCount
Write-Host "PASS: $decodedCount decoded fixtures have identical dimensions, output format/type/origin, and every copied pixel byte; both DLLs rejected $rejectedCount fixture(s)."
Write-Host 'TGA comparisons exercise DevIL only; production currently uses its own TGA decoder.'
