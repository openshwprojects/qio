<#
.SYNOPSIS
Prepare the pinned sources for the Windows x86 DevIL rebuild.
.DESCRIPTION
Requires Git and a tar executable with ZIP support (Windows includes bsdtar).
Downloads and temporary files stay under BuildDirectory. ArchiveDirectory is
an optional read-only cache containing the archive names from sources.json.

A completed source-paths.json records the preparation inputs and actual roots.
Matching completed preparations can be reused after checking archive hashes,
preparation inputs, and required source roots. Reuse does not verify every
extracted file: the build stage may have modified its own source configuration.
Incomplete or mismatched preparations are never overwritten: select a fresh
BuildDirectory instead.
.EXAMPLE
./prepare-sources.ps1 -BuildDirectory 'W:/builds/DevIL sources' -ArchiveDirectory 'W:/archive cache'
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BuildDirectory,
    [string]$ArchiveDirectory
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2

function Assert-FileHash([string]$Path, [string]$Expected) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Required input is missing: $Path"
    }
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $Expected.ToLowerInvariant()) {
        throw "SHA-256 mismatch for $Path. Expected $Expected; found $actual. Existing files are not replaced."
    }
}

function Assert-ArchivePaths([string]$ArchivePath) {
    $entries = @(& $script:tarCommand -tf $ArchivePath)
    if ($LASTEXITCODE -ne 0 -or $entries.Count -eq 0) {
        throw "Cannot list archive: $ArchivePath"
    }
    foreach ($entry in $entries) {
        $normalized = $entry.Replace('\', '/')
        if ($normalized -match '(^/|^[A-Za-z]:|(^|/)\.\.(/|$))') {
            throw "Archive contains a path outside its extraction directory: $entry"
        }
    }
}

$BuildDirectory = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory))
if ($ArchiveDirectory) {
    $ArchiveDirectory = (Resolve-Path -LiteralPath $ArchiveDirectory).Path
    if (-not (Test-Path -LiteralPath $ArchiveDirectory -PathType Container)) {
        throw "ArchiveDirectory is not a directory: $ArchiveDirectory"
    }
}
$downloadsDirectory = Join-Path $BuildDirectory 'downloads'
$temporaryDirectory = Join-Path $BuildDirectory 'tmp'
$sourcesDirectory = Join-Path $BuildDirectory 'sources'
$sourcePathsFile = Join-Path $BuildDirectory 'source-paths.json'
$manifestFile = Join-Path $PSScriptRoot 'sources.json'
$manifest = Get-Content -LiteralPath $manifestFile -Raw -Encoding UTF8 | ConvertFrom-Json
if ($manifest.schema_version -ne 1) { throw 'Unsupported source manifest version.' }
$manifestHash = (Get-FileHash -LiteralPath $manifestFile -Algorithm SHA256).Hash.ToLowerInvariant()
$preparationScriptHash = (Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant()

$gitCommand = @(Get-Command git -CommandType Application -ErrorAction Stop)[0].Source
$script:tarCommand = @(Get-Command tar -CommandType Application -ErrorAction Stop)[0].Source

# These paths describe the contents of the hash-pinned upstream archives.
$sourceSubdirectories = @{
    devil = 'DevIL-1.8.0/DevIL'
    libpng = 'libpng-1.6.59'
    zlib = 'zlib-1.4'
    jpeg = 'jpeg-9b'
    tiff = 'tiff-4.7.2'
    jasper = 'jasper-4.2.9'
    lcms = 'Little-CMS-lcms2.20'
    mng = 'libmng-2.0.3'
    squish = '.'
}
$requiredSourceFiles = @{
    devil = 'src-IL/src/il_png.cpp'
    libpng = 'png.h'
    zlib = 'zlib.h'
    jpeg = 'jpeglib.h'
    tiff = 'libtiff/tiffio.h'
    jasper = 'CMakeLists.txt'
    lcms = 'include/lcms2.h'
    mng = 'libmng.h'
    squish = 'squish.h'
}

if (Test-Path -LiteralPath $sourcesDirectory) {
    if (-not (Test-Path -LiteralPath $sourcePathsFile -PathType Leaf)) {
        throw "Incomplete preparation at $sourcesDirectory. Use a fresh BuildDirectory; existing source trees are not replaced."
    }
}
$existingPreparation = $null
if (Test-Path -LiteralPath $sourcePathsFile) {
    try {
        $existingPreparation = Get-Content -LiteralPath $sourcePathsFile -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($existingPreparation.schema_version -ne 1 -or
            $existingPreparation.status -ne 'prepared' -or
            $existingPreparation.manifest_sha256 -ne $manifestHash -or
            $existingPreparation.preparation_script_sha256 -ne $preparationScriptHash -or
            $existingPreparation.build_directory -ne $BuildDirectory) {
            throw 'Preparation inputs or location differ.'
        }
    } catch {
        throw "Mismatched or incomplete preparation in $BuildDirectory. Use a fresh BuildDirectory. $($_.Exception.Message)"
    }
}

foreach ($patch in $manifest.patches.application_order) {
    Assert-FileHash (Join-Path $PSScriptRoot $patch.file) $patch.sha256
}
foreach ($source in $manifest.sources) {
    if (-not $sourceSubdirectories.ContainsKey($source.id) -or
        [IO.Path]::GetFileName($source.archive_name) -ne $source.archive_name) {
        throw "Unsupported source layout or archive name: $($source.id)"
    }
}

foreach ($directory in @($BuildDirectory, $downloadsDirectory, $temporaryDirectory)) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}
$previousTemp = $env:TEMP
$previousTmp = $env:TMP
try {
    $env:TEMP = $temporaryDirectory
    $env:TMP = $temporaryDirectory

    $sourcePaths = [ordered]@{}
    foreach ($source in $manifest.sources) {
        $archivePath = Join-Path $downloadsDirectory $source.archive_name
        if (-not (Test-Path -LiteralPath $archivePath)) {
            $cachedArchive = if ($ArchiveDirectory) { Join-Path $ArchiveDirectory $source.archive_name } else { $null }
            $temporaryArchive = Join-Path $temporaryDirectory ($source.archive_name + '.' + [Guid]::NewGuid().ToString('N') + '.download')
            if ($cachedArchive -and (Test-Path -LiteralPath $cachedArchive -PathType Leaf)) {
                Assert-FileHash $cachedArchive $source.sha256
                Copy-Item -LiteralPath $cachedArchive -Destination $temporaryArchive
            } else {
                Write-Host "Downloading $($source.name) $($source.version)"
                [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
                Invoke-WebRequest -UseBasicParsing -Uri $source.url -OutFile $temporaryArchive
            }
            Assert-FileHash $temporaryArchive $source.sha256
            Move-Item -LiteralPath $temporaryArchive -Destination $archivePath
        }
        Assert-FileHash $archivePath $source.sha256
        $extractionDirectory = Join-Path $sourcesDirectory $source.id
        $sourceRoot = [IO.Path]::GetFullPath((Join-Path $extractionDirectory $sourceSubdirectories[$source.id]))
        $entry = [ordered]@{
            root = $sourceRoot
            extraction_directory = $extractionDirectory
            archive_path = $archivePath
            archive_sha256 = $source.sha256
        }
        if ($source.id -eq 'devil') { $entry.patch_root = Split-Path -Parent $sourceRoot }
        $sourcePaths[$source.id] = $entry
    }

    if ($existingPreparation) {
        foreach ($source in $manifest.sources) {
            $expected = $sourcePaths[$source.id]
            $property = $existingPreparation.sources.PSObject.Properties[$source.id]
            if (-not $property -or
                $property.Value.root -ne $expected.root -or
                $property.Value.extraction_directory -ne $expected.extraction_directory -or
                $property.Value.archive_path -ne $expected.archive_path -or
                $property.Value.archive_sha256 -ne $expected.archive_sha256 -or
                -not (Test-Path -LiteralPath (Join-Path $expected.root $requiredSourceFiles[$source.id]) -PathType Leaf)) {
                throw "Mismatched or incomplete prepared source: $($source.id). Use a fresh BuildDirectory."
            }
        }
        if ($existingPreparation.sources.devil.patch_root -ne $sourcePaths.devil.patch_root) {
            throw 'Mismatched DevIL patch root. Use a fresh BuildDirectory.'
        }
        Write-Host "Reusing prepared source roots (archives and preparation inputs verified): $sourcePathsFile"
        Write-Output $sourcePathsFile
        return
    }

    foreach ($source in $manifest.sources) {
        $entry = $sourcePaths[$source.id]
        Assert-ArchivePaths $entry.archive_path
        New-Item -ItemType Directory -Path $entry.extraction_directory | Out-Null
        Write-Host "Extracting $($source.name) $($source.version)"
        # Windows commonly disallows creating symlinks. JasPer's two Unix script
        # links can be represented by ordinary copies of their archived target.
        $extractionOptions = @()
        if ($source.id -eq 'jasper') {
            $extractionOptions = @(
                '--exclude=jasper-4.2.9/test/bin/base_utilities',
                '--exclude=jasper-4.2.9/build/base_utilities'
            )
        }
        & $script:tarCommand @extractionOptions -xf $entry.archive_path -C $entry.extraction_directory
        if ($LASTEXITCODE -ne 0) { throw "Extraction failed: $($source.id). Use a fresh BuildDirectory before retrying." }
        if ($source.id -eq 'jasper') {
            foreach ($relativeDestination in @('test/bin/base_utilities', 'build/base_utilities')) {
                Copy-Item -LiteralPath (Join-Path $entry.root 'bin/base_utilities') -Destination (Join-Path $entry.root $relativeDestination)
            }
        }
        if (-not (Test-Path -LiteralPath (Join-Path $entry.root $requiredSourceFiles[$source.id]) -PathType Leaf)) {
            throw "Unexpected source layout: $($source.id). Use a fresh BuildDirectory before retrying."
        }
    }

    # Prevent Git from discovering QIO's parent repository while applying patches
    # to the standalone source archive. No Git repository is created or modified.
    $previousGitCeiling = $env:GIT_CEILING_DIRECTORIES
    try {
        $env:GIT_CEILING_DIRECTORIES = $sourcePaths.devil.extraction_directory
        foreach ($patch in $manifest.patches.application_order) {
            $patchPath = Join-Path $PSScriptRoot $patch.file
            Write-Host "Applying $($patch.file)"
            & $gitCommand -C $sourcePaths.devil.patch_root apply --check --ignore-space-change --ignore-whitespace --whitespace=nowarn $patchPath
            if ($LASTEXITCODE -ne 0) { throw "Patch check failed: $($patch.file). Use a fresh BuildDirectory before retrying." }
            & $gitCommand -C $sourcePaths.devil.patch_root apply --ignore-space-change --ignore-whitespace --whitespace=nowarn $patchPath
            if ($LASTEXITCODE -ne 0) { throw "Patch failed: $($patch.file). Use a fresh BuildDirectory before retrying." }
        }
    } finally {
        $env:GIT_CEILING_DIRECTORIES = $previousGitCeiling
    }

    $prepared = [ordered]@{
        schema_version = 1
        status = 'prepared'
        prepared_at_utc = [DateTime]::UtcNow.ToString('o')
        build_directory = $BuildDirectory
        manifest_sha256 = $manifestHash
        preparation_script_sha256 = $preparationScriptHash
        sources = $sourcePaths
        applied_patches = @($manifest.patches.application_order | ForEach-Object {
            [ordered]@{ file = $_.file; sha256 = $_.sha256 }
        })
    }
    $temporaryMap = Join-Path $temporaryDirectory ('source-paths.' + [Guid]::NewGuid().ToString('N') + '.json')
    [IO.File]::WriteAllText($temporaryMap, ($prepared | ConvertTo-Json -Depth 8), (New-Object Text.UTF8Encoding($false)))
    Move-Item -LiteralPath $temporaryMap -Destination $sourcePathsFile
    Write-Host "Prepared source map: $sourcePathsFile"
    Write-Output $sourcePathsFile
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
}
