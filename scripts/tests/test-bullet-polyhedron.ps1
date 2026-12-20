<#
.SYNOPSIS
Compare Bullet hull features and contacts with/without optional SAT internal boxes.
.DESCRIPTION
Builds both variants of the two affected Bullet sources and links the existing
Release BulletCollision/LinearMath libraries. Does not rebuild or deploy game DLLs.
Exact comparisons cover hull vertices, face planes/connectivity, unique edges,
local centers, and contact manifolds on QIO's GJK/polyhedral-clipping path.
Contacts with btDispatcherInfo::m_enableSatConvex, which QIO never enables, are
compared and reported but may differ: internal boxes can select a different
separating axis there.
Seven synthetic hulls are always tested; optional plane fixtures add map brushes.
Use extract-bsp-brush-planes.py to create those fixtures from local map PK3 files.
Timing excludes plane conversion, hull construction, destruction and test output.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-bullet-polyhedron.ps1
#>
[CmdletBinding()]
param(
    [string]$Vs2008Root,
    [string[]]$PlaneFixtures = @(),
    [switch]$BuildOnly,
    [switch]$RunOnly,
    [ValidateRange(1, 2)][int]$Pairs = 1
)

$ErrorActionPreference = 'Stop'
if ($BuildOnly -and $RunOnly) { throw 'Choose BuildOnly or RunOnly, not both.' }
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\startup-next\physics'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$bulletRoot = Join-Path $repoRoot 'code\external\bullet-2.80-rev2531'
$includeDirectory = Join-Path $bulletRoot 'src'
$fixture = Join-Path $PSScriptRoot 'bullet-polyhedron-test.cpp'
$sources = @(
    $fixture
    (Join-Path $includeDirectory 'BulletCollision\CollisionShapes\btConvexPolyhedron.cpp')
    (Join-Path $includeDirectory 'BulletCollision\NarrowPhaseCollision\btPolyhedralContactClipping.cpp')
)
$libraries = @(
    (Join-Path $bulletRoot 'lib\BulletCollision.lib')
    (Join-Path $bulletRoot 'lib\LinearMath.lib')
)
if (-not $Vs2008Root) {
    if ($env:VS90COMNTOOLS) {
        $Vs2008Root = [IO.Path]::GetFullPath((Join-Path $env:VS90COMNTOOLS '..\..'))
    } else {
        $programFilesDirectory = ${env:ProgramFiles(x86)}
        if (-not $programFilesDirectory) { $programFilesDirectory = $env:ProgramFiles }
        $Vs2008Root = Join-Path $programFilesDirectory 'Microsoft Visual Studio 9.0'
    }
}
$environmentScript = Join-Path $Vs2008Root 'Common7\Tools\vsvars32.bat'
$PlaneFixtures = @($PlaneFixtures | ForEach-Object { [IO.Path]::GetFullPath($_) })
foreach ($path in @($repoRoot, $Vs2008Root) + $PlaneFixtures) {
    if ($path -match '[%"\r\n]') { throw 'Build/test paths must not contain percent signs, quotes, or newlines.' }
}
foreach ($path in $sources + $libraries + $PlaneFixtures + @($environmentScript)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required file missing: $path" }
}
New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null

if (-not $RunOnly) {
    foreach ($variant in @('before', 'after')) {
        $variantDirectory = Join-Path $buildDirectory $variant
        New-Item -ItemType Directory -Force -Path $variantDirectory | Out-Null
        $enabled = if ($variant -eq 'before') { 1 } else { 0 }
        $commandFile = Join-Path $variantDirectory 'build.cmd'
        $quotedSources = ($sources | ForEach-Object { '"{0}"' -f $_ }) -join ' '
        $quotedLibraries = ($libraries | ForEach-Object { '"{0}"' -f $_ }) -join ' '
        $commands = @(
            '@echo off'
            'setlocal DisableDelayedExpansion'
            ('set "TEMP={0}"' -f $temporaryDirectory)
            ('set "TMP={0}"' -f $temporaryDirectory)
            ('call "{0}"' -f $environmentScript)
            'if errorlevel 1 exit /b %errorlevel%'
            ('pushd "{0}"' -f $variantDirectory)
            ('cl /nologo /O2 /Ob2 /MT /fp:fast /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DBT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS={0} /I"{1}" /Fe"bullet-polyhedron-test.exe" {2} {3}' -f $enabled, $includeDirectory, $quotedSources, $quotedLibraries)
            'exit /b %errorlevel%'
        )
        Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
        $buildLog = Join-Path $variantDirectory 'build.log'
        & $env:ComSpec /d /s /c ('"{0}"' -f $commandFile) > $buildLog 2>&1
        if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $buildLog; throw "Failed to build $variant fixture." }
        Write-Host "Built $variant variant. Log: $buildLog"
    }
}
if ($BuildOnly) { return }

# Two pairs use ABBA order to reduce drift; each process performs a complete
# correctness comparison and times initialization for every supplied hull.
$variants = if ($Pairs -eq 2) { @('before', 'after', 'after', 'before') } else { @('before', 'after') }
$reference = $null
$results = @()
for ($index = 0; $index -lt $variants.Count; ++$index) {
    $variant = $variants[$index]
    $executable = Join-Path $buildDirectory "$variant\bullet-polyhedron-test.exe"
    $features = Join-Path $buildDirectory ('run-{0:00}-{1}-features.tsv' -f ($index + 1), $variant)
    $metrics = Join-Path $buildDirectory ('run-{0:00}-{1}-metrics.tsv' -f ($index + 1), $variant)
    & $executable $features $metrics @PlaneFixtures
    if ($LASTEXITCODE -ne 0) { throw "The $variant fixture failed." }
    $featureHash = (Get-FileHash -LiteralPath $features -Algorithm SHA256).Hash
    # Lines tagged pair/contact with SAT=1 exercise only the optional SAT path.
    $allLines = [IO.File]::ReadAllLines($features)
    $satLines = @($allLines | Where-Object { $_ -match '^(pair|contact)\t1\t' })
    $productionLines = @($allLines | Where-Object { $_ -notmatch '^(pair|contact)\t1\t' })
    $satPathDifferingLines = 0
    if ($reference) {
        $productionDiff = @(Compare-Object $reference.ProductionLines $productionLines -SyncWindow 0)
        if ($productionDiff.Count -or $reference.ProductionLines.Count -ne $productionLines.Count) {
            $productionDiff | Select-Object -First 12 | Format-Table
            throw "Hull features or GJK/clipping contacts differ: $($reference.Path) versus $features"
        }
        # Line-by-line count; a length difference counts each extra line.
        $common = [Math]::Min($reference.SatLines.Count, $satLines.Count)
        for ($line = 0; $line -lt $common; ++$line) {
            if ($reference.SatLines[$line] -cne $satLines[$line]) { ++$satPathDifferingLines }
        }
        $satPathDifferingLines += [Math]::Abs($reference.SatLines.Count - $satLines.Count)
    } else {
        $reference = @{ Hash = $featureHash; Path = $features; ProductionLines = $productionLines; SatLines = $satLines }
    }
    $total = (Get-Content -LiteralPath $metrics -Tail 1) -split "`t"
    $results += [pscustomobject]@{
        variant = $variant; hulls = [int]$total[1]; initializationMs = [double]::Parse($total[2], [Globalization.CultureInfo]::InvariantCulture)
        featuresSha256 = $featureHash; features = $features; metrics = $metrics
        satPathLines = $satLines.Count; satPathDifferingLines = $satPathDifferingLines
    }
}
$resultPath = Join-Path $buildDirectory 'results.json'
$results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $resultPath -Encoding UTF8
Write-Host "PASS: exact hull-feature and GJK/clipping contact comparison; results: $resultPath"
$results | Select-Object variant, hulls, initializationMs, satPathLines, satPathDifferingLines | Format-Table
