# Run through scripts/build-modern-devil.ps1, which supplies the x86 VC environment.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BuildDirectory,
    [Parameter(Mandatory = $true)][string]$CMakePath,
    [string]$NinjaPath,
    [string]$SourceMap,
    [ValidateRange(1, 16)][int]$ParallelJobs = 2
)
$ErrorActionPreference = 'Stop'
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x86') { throw 'Run this build in a Visual Studio x86 environment.' }
$BuildDirectory = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory))
if (-not $SourceMap) { $SourceMap = Join-Path $BuildDirectory 'source-paths.json' }
$SourceMap = (Resolve-Path -LiteralPath $SourceMap).Path
$sourceInfo = Get-Content -LiteralPath $SourceMap -Raw -Encoding UTF8 | ConvertFrom-Json
$roots = @{}
foreach ($id in @('devil','libpng','zlib','jpeg','lcms','jasper','tiff','mng','squish')) {
    $roots[$id] = (Resolve-Path -LiteralPath $sourceInfo.sources.$id.root).Path
}
$prefix = Join-Path $BuildDirectory 'prefix'
$logs = Join-Path $BuildDirectory 'logs'
$temporaryDirectory = Join-Path $BuildDirectory 'tmp'
$core = Join-Path $BuildDirectory 'core'
$objects = Join-Path $core 'obj'
New-Item -ItemType Directory -Force -Path $prefix, $logs, $temporaryDirectory, $objects | Out-Null
$oldTemp = $env:TEMP
$oldTmp = $env:TMP
$env:TEMP = $temporaryDirectory
$env:TMP = $temporaryDirectory

function Invoke-Logged([string]$Executable, [string[]]$Arguments, [string]$Log) {
    # Windows PowerShell wraps native stderr (including compiler warnings) as errors.
    # The executable's exit code is the success criterion.
    $ErrorActionPreference = 'Continue'
    & $Executable @Arguments *> $Log
    if ($LASTEXITCODE) { throw "Command failed with exit code $LASTEXITCODE. See $Log" }
}
function Get-Sha256([string]$Path) {
    # Avoid depending on command autoloading in the x86 VC PowerShell environment.
    $stream = [IO.File]::OpenRead($Path)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '') }
    finally { $algorithm.Dispose(); $stream.Dispose() }
}
function Build-Codec([string]$Name, [string]$Source, [string[]]$Options) {
    $generator = if ($NinjaPath) { 'Ninja' } else { 'NMake Makefiles' }
    $suffix = if ($NinjaPath) { 'fast' } else { 'nmake' }
    $build = Join-Path $BuildDirectory "build-$Name-$suffix"
    $common = @('-G',$generator,'-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_TRY_COMPILE_CONFIGURATION=Release',
        '-DCMAKE_TRY_COMPILE_TARGET_TYPE=EXECUTABLE',
        '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded','-DCMAKE_POLICY_DEFAULT_CMP0091=NEW',
        '-DCMAKE_C_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /MT /arch:SSE2',
        '-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /MT /arch:SSE2',
        "-DCMAKE_INSTALL_PREFIX=$prefix","-DCMAKE_PREFIX_PATH=$prefix",'-DBUILD_SHARED_LIBS=OFF',
        "-DZLIB_LIBRARY=$prefix\lib\libzs.lib", "-DZLIB_LIBRARY_RELEASE=$prefix\lib\libzs.lib",
        "-DZLIB_LIBRARY_DEBUG=$prefix\lib\libzs.lib", "-DZLIB_INCLUDE_DIR=$prefix\include")
    if ($NinjaPath) { $common += "-DCMAKE_MAKE_PROGRAM=$NinjaPath" }
    Write-Host "Configuring and building $Name"
    # CMake embeds some cache paths in generated scripts; backslashes become escapes.
    $configureArguments = @('-S',$Source,'-B',$build) + $common + $Options |
        ForEach-Object { $_.Replace('\', '/') }
    Invoke-Logged $CMakePath $configureArguments (Join-Path $logs "$Name-configure.log")
    $buildArguments = @('--build',$build)
    if ($NinjaPath) { $buildArguments += @('--parallel',"$ParallelJobs") }
    Invoke-Logged $CMakePath $buildArguments (Join-Path $logs "$Name-build.log")
    Invoke-Logged $CMakePath @('--install',$build) (Join-Path $logs "$Name-install.log")
}

try {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'jpeg-CMakeLists.txt') -Destination (Join-Path $roots.jpeg 'CMakeLists.txt')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'config.h') -Destination (Join-Path $roots.devil 'src-IL\include\config.h')
    # libmng's ZIP ships a Linux config.h. Let CMake's Windows header take its place.
    $mngConfig = Join-Path $roots.mng 'config.h'
    if (Test-Path -LiteralPath $mngConfig) {
        $savedConfig = Join-Path $roots.mng 'config.h.upstream'
        if (Test-Path -LiteralPath $savedConfig) { throw 'Both original and saved libmng config.h exist; use a fresh source preparation.' }
        Move-Item -LiteralPath $mngConfig -Destination $savedConfig
    }
    Build-Codec 'zlib' $roots.zlib @('-DZLIB_BUILD_SHARED=OFF','-DZLIB_BUILD_STATIC=ON','-DZLIB_BUILD_TESTING=OFF')
    Build-Codec 'png' $roots.libpng @('-DAWK=OFF',"-DPNG_LIBCONF_HEADER=$($roots.libpng)\scripts\pnglibconf.h.prebuilt",
        '-DPNG_SHARED=OFF','-DPNG_STATIC=ON','-DPNG_TESTS=OFF','-DPNG_TOOLS=OFF',
        '-DPNG_HARDWARE_OPTIMIZATIONS=ON','-DPNG_INTEL_SSE=on')
    Build-Codec 'jpeg' $roots.jpeg @()
    Build-Codec 'lcms' $roots.lcms @('-DLCMS2_BUILD_SHARED=OFF','-DLCMS2_BUILD_STATIC=ON',
        '-DLCMS2_BUILD_TOOLS=OFF','-DLCMS2_BUILD_TESTS=OFF')
    $jpegOptions = @("-DJPEG_LIBRARY=$prefix\lib\jpeg.lib","-DJPEG_INCLUDE_DIR=$prefix\include")
    Build-Codec 'jasper' $roots.jasper (@('-DJAS_ENABLE_DOC=OFF','-DJAS_ENABLE_PROGRAMS=OFF',
        '-DJAS_ENABLE_LIBHEIF=OFF','-DJAS_ENABLE_OPENGL=OFF','-DJAS_ENABLE_CMAKE_PACKAGE_CONFIG=ON') + $jpegOptions)
    Build-Codec 'tiff' $roots.tiff (@('-Dtiff-static=ON','-Dtiff-tools=OFF','-Dtiff-tests=OFF',
        '-Dtiff-contrib=OFF','-Dtiff-docs=OFF','-Dtiff-cxx=OFF','-Dtiff-opengl=OFF',
        '-Djpeg-prefer-standard=ON','-Djpeg=ON','-Dzlib=ON','-Dlibdeflate=OFF','-Djbig=OFF',
        '-Dlzma=OFF','-Dzstd=OFF','-Dwebp=OFF','-Dlerc=OFF') + $jpegOptions)
    Build-Codec 'mng' $roots.mng (@('-DBUILD_STATIC_LIBS=ON','-DBUILD_SHARED_LIBS=OFF',
        '-DWITH_LCMS2=ON','-DWITH_LCMS1=OFF','-DENABLE_SUPPORT_FULL=ON','-DWITH_JPEG=ON','-DBUILD_MAN=OFF',
        "-DLCMS2_LIBRARY=$prefix\lib\lcms2.lib","-DLCMS2_INCLUDE_DIR=$prefix\include") + $jpegOptions)
    Build-Codec 'squish' $roots.squish @('-DBUILD_SHARED_LIBS=OFF','-DBUILD_SQUISH_WITH_OPENMP=OFF',
        '-DBUILD_SQUISH_EXTRA=OFF','-DBUILD_SQUISH_WITH_SSE2=ON','-DCMAKE_CXX_FLAGS=/DSQUISH_USE_SSE=2')

    $compiler = (Get-Command cl.exe -ErrorAction Stop).Source
    $linker = (Get-Command link.exe -ErrorAction Stop).Source
    $resourceCompiler = (Get-Command rc.exe -ErrorAction Stop).Source
    $compileArguments = @('/nologo','/c',"/MP$ParallelJobs",'/O2','/MT','/EHsc','/arch:SSE2',
        '/DWIN32','/DNDEBUG','/DIL_DLL','/DJPEGSTATIC','/D_CRT_SECURE_NO_WARNINGS',
        ('/I"{0}"' -f (Join-Path $roots.devil 'src-IL\include')),
        ('/I"{0}"' -f (Join-Path $roots.devil 'include')),
        ('/I"{0}"' -f (Join-Path $prefix 'include')),('/Fo"{0}\\"' -f $objects))
    $compileArguments += Get-ChildItem -LiteralPath (Join-Path $roots.devil 'src-IL\src') -Filter '*.cpp' -File |
        Sort-Object Name | ForEach-Object { '"{0}"' -f $_.FullName }
    $compileResponse = Join-Path $core 'compile.rsp'
    Set-Content -LiteralPath $compileResponse -Value $compileArguments -Encoding Default
    Write-Host 'Compiling DevIL core'
    Invoke-Logged $compiler @("@$compileResponse") (Join-Path $logs 'core-compile.log')
    $resources = Join-Path $roots.devil 'src-IL\msvc'
    $resourceFile = Join-Path $core 'DevIL.res'
    Invoke-Logged $resourceCompiler @('/nologo','/fo',$resourceFile,'/i',$resources,(Join-Path $resources 'IL.rc')) (Join-Path $logs 'core-resource.log')
    $dll = Join-Path $core 'DevIL.dll'
    $linkArguments = @('/nologo','/DLL','/MACHINE:X86','/OPT:REF','/OPT:ICF',
        ('/DEF:"{0}"' -f (Join-Path $resources 'il.def')),('/OUT:"{0}"' -f $dll),
        ('/IMPLIB:"{0}"' -f (Join-Path $core 'DevIL.lib')),('"{0}"' -f $resourceFile))
    $linkArguments += Get-ChildItem -LiteralPath $objects -Filter '*.obj' -File |
        Sort-Object Name | ForEach-Object { '"{0}"' -f $_.FullName }
    foreach ($library in @('libpng16_static.lib','libzs.lib','jpeg.lib','lcms2.lib','jasper.lib','tiff.lib','libmng.lib','squish.lib')) {
        $libraryPath = Join-Path $prefix "lib\$library"
        if (-not (Test-Path -LiteralPath $libraryPath)) { throw "Missing static dependency: $libraryPath" }
        $linkArguments += '"{0}"' -f $libraryPath
    }
    $linkArguments += @('kernel32.lib','user32.lib','gdi32.lib','advapi32.lib')
    $linkResponse = Join-Path $core 'link.rsp'
    Set-Content -LiteralPath $linkResponse -Value $linkArguments -Encoding Default
    Invoke-Logged $linker @("@$linkResponse") (Join-Path $logs 'core-link.log')
    $manifest = [ordered]@{
        source_map = [IO.Path]::GetFullPath($SourceMap)
        compiler = $compiler
        compiler_version = (Get-Item -LiteralPath $compiler).VersionInfo.FileVersion
        architecture = 'x86'
        crt = 'static /MT'
        png_sse2 = $true
        dll = $dll
        dll_sha256 = Get-Sha256 $dll
        source_manifest_sha256 = Get-Sha256 (Join-Path $PSScriptRoot 'sources.json')
        build_script_sha256 = Get-Sha256 $PSCommandPath
    }
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $BuildDirectory 'build-manifest.json') -Encoding UTF8
    Write-Host "Built $dll"
} finally {
    $env:TEMP = $oldTemp
    $env:TMP = $oldTmp
}
