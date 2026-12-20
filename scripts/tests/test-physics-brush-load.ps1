<#
.SYNOPSIS
Verify and time deferred polyhedral features for static world brushes.
.DESCRIPTION
Builds physics-brush-load-bench.cpp against the Release Bullet libraries, with
SAT internal objects enabled, and also disabled when btConvexPolyhedron.h offers
BT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS. For every plane fixture, the
verify mode requires bit-identical points, AABBs and polyhedral features
between eager and deferred brushes; identical contacts against a featured hull,
a box, a sphere and a capsule for every 23rd brush; and identical transforms
after a dynamic hull settles on every 230th brush. Capsules and spheres must
never trigger a deferred build. Each fixture is then loaded eagerly and
deferred in ABBA order to report production load-stage timings.

Rebuild the Bullet libraries first (scripts/build-vs2008.ps1): the deferred
flag changes btPolyhedralConvexShape's layout. Create fixtures from local map
PK3 files with extract-bsp-brush-planes.py; no map data is checked in.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-physics-brush-load.ps1 -PlaneFixtures build\startup-next\physics\cqb_ds_b3.planes
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string[]]$PlaneFixtures,
    [string]$Vs2008Root,
    [switch]$SkipTiming
)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDirectory = Join-Path $repoRoot 'build\tests\physics-brush-load'
$temporaryDirectory = Join-Path $buildDirectory 'tmp'
$bulletRoot = Join-Path $repoRoot 'code\external\bullet-2.80-rev2531'
$includeDirectory = Join-Path $bulletRoot 'src'
$fixture = Join-Path $PSScriptRoot 'physics-brush-load-bench.cpp'
# Compiled from source so each variant uses its own SAT internal-object setting.
$sources = @(
    $fixture
    (Join-Path $includeDirectory 'BulletCollision\CollisionShapes\btConvexPolyhedron.cpp')
    (Join-Path $includeDirectory 'BulletCollision\CollisionShapes\btPolyhedralConvexShape.cpp')
    (Join-Path $includeDirectory 'BulletCollision\NarrowPhaseCollision\btPolyhedralContactClipping.cpp')
)
$libraries = @(
    (Join-Path $bulletRoot 'lib\BulletDynamics.lib')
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
$header = Get-Content -LiteralPath (Join-Path $includeDirectory 'BulletCollision\CollisionShapes\btPolyhedralConvexShape.h') -Raw
if ($header -notmatch 'deferPolyhedralFeatures') { throw 'Bullet headers lack deferPolyhedralFeatures.' }
New-Item -ItemType Directory -Force -Path $temporaryDirectory | Out-Null
# Test both SAT internal-object settings only when btConvexPolyhedron.h offers
# the switch; otherwise internal objects are always compiled in.
$polyhedronHeader = Get-Content -LiteralPath (Join-Path $includeDirectory 'BulletCollision\CollisionShapes\btConvexPolyhedron.h') -Raw
$switchable = $polyhedronHeader -match 'BT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS'
$variants = if ($switchable) { @(1, 0) } else { @(1) }

$executables = @{}
foreach ($internalObjects in $variants) {
    $variantDirectory = Join-Path $buildDirectory "sat-internal-$internalObjects"
    New-Item -ItemType Directory -Force -Path $variantDirectory | Out-Null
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
        ('cl /nologo /O2 /Ob2 /MT /fp:fast /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DBT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS={0} /I"{1}" /Fe"physics-brush-load-bench.exe" {2} {3}' -f $internalObjects, $includeDirectory, $quotedSources, $quotedLibraries)
        'exit /b %errorlevel%'
    )
    Set-Content -LiteralPath $commandFile -Value $commands -Encoding Default
    $buildLog = Join-Path $variantDirectory 'build.log'
    & $env:ComSpec /d /s /c ('"{0}"' -f $commandFile) > $buildLog 2>&1
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $buildLog; throw "Failed to build SAT internal-object variant $internalObjects." }
    $executables[$internalObjects] = Join-Path $variantDirectory 'physics-brush-load-bench.exe'
}

function Read-Metrics([string[]]$lines) {
    $metrics = [ordered]@{}
    foreach ($line in $lines) {
        $parts = $line -split "`t"
        if ($parts.Count -eq 2) { $metrics[$parts[0]] = $parts[1] }
    }
    return $metrics
}

$results = @()
foreach ($planes in $PlaneFixtures) {
    foreach ($internalObjects in $variants) {
        $output = & $executables[$internalObjects] verify $planes
        if ($LASTEXITCODE -ne 0 -or ($output -notcontains 'PASS')) { $output; throw "Verification failed: $planes (SAT internal objects $internalObjects)" }
        $metrics = Read-Metrics $output
        Write-Host ("PASS {0}, SAT internal objects {1}: {2} feature sets, {3} contact cases, {4} simulated drops" -f
            [IO.Path]::GetFileName($planes), $internalObjects, $metrics['verifiedFeatureSets'], $metrics['contactCases'], $metrics['simulatedDrops'])
        $results += [pscustomobject]@{ fixture = $planes; satInternalObjects = $internalObjects; mode = 'verify'; metrics = $metrics }
    }
    if ($SkipTiming) { continue }
    # Production build setting for timings; ABBA order reduces drift.
    $internalObjects = if ($polyhedronHeader -match 'define BT_ENABLE_POLYHEDRAL_SAT_INTERNAL_OBJECTS 0') { 0 } else { 1 }
    foreach ($mode in @('eager', 'deferred', 'deferred', 'eager')) {
        $output = & $executables[$internalObjects] $mode $planes
        if ($LASTEXITCODE -ne 0) { $output; throw "Timing run failed: $mode $planes" }
        $metrics = Read-Metrics $output
        Write-Host ("{0,-8} {1}: total {2} ms (vertices {3}, shapes+features {4}, bodies {5})" -f
            $mode, [IO.Path]::GetFileName($planes), $metrics['ms.total'], $metrics['ms.vertices'], $metrics['ms.shapeAndFeatures'], $metrics['ms.body'])
        $results += [pscustomobject]@{ fixture = $planes; satInternalObjects = $internalObjects; mode = $mode; metrics = $metrics }
    }
}
$resultPath = Join-Path $buildDirectory 'results.json'
$results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $resultPath -Encoding UTF8
Write-Host "PASS: deferred world-brush features match eager initialization; results: $resultPath"
