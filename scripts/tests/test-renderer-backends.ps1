<#
.SYNOPSIS
Run the Qio cross-backend renderer unit, shader, DLL, and live engine verification suite.
.DESCRIPTION
1. Compiles and runs scripts/tests/renderer-backends-test.cpp with Visual C++ 2008 to verify:
   - All 7 backend DLLs (GL, NULL, DX9, DX10, DX11, Vulkan, Metal) load and register distinct modules & rbAPI_i types.
   - DRY backEndShared state, clip-space matrices, mipmaps, screenshot conversion, and procedural geometry.
   - All 42 unified HLSL shaders compile cleanly across SM 3.0 (DX9), SM 4.0 (DX10), and SM 5.0 (DX11).
   - All 14 Vulkan SPIR-V binaries (.spv) pass header validation and live Vulkan ICD vkCreateShaderModule acceptance.
   - All 7 Apple Metal (.metal) shaders pass VFS #include expansion and structural/lexical validation.
2. Runs bounded live qio.exe verification passes on 20kdm2 across NULL, DX10, DX11 (with bloom post-processing),
   Vulcan (Vulkan alias), and Metal, verifying clean exit codes and non-empty rendered TGA screenshots.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-renderer-backends.ps1
#>
[CmdletBinding()]
param(
    [string]$Vs2008Root,
    [switch]$SkipLiveEngineRuns
)

$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$buildDir = Join-Path $repoRoot 'build\tests\renderer-backends'
$tmpDir = Join-Path $buildDir 'tmp'
$homeDir = Join-Path $buildDir 'runtime-home'
$baseQioDir = Join-Path $repoRoot 'game\baseqio'
$systemDir = Join-Path $repoRoot 'game\system'
$gameDir = Join-Path $repoRoot 'game'

if (-not $Vs2008Root) {
    if ($env:VS90COMNTOOLS) {
        $Vs2008Root = [IO.Path]::GetFullPath((Join-Path $env:VS90COMNTOOLS '..\..'))
    } else {
        $pf = ${env:ProgramFiles(x86)}
        if (-not $pf) { $pf = $env:ProgramFiles }
        $Vs2008Root = Join-Path $pf 'Microsoft Visual Studio 9.0'
    }
}
$Vs2008Root = [IO.Path]::GetFullPath($Vs2008Root)
$vsvars = Join-Path $Vs2008Root 'Common7\Tools\vsvars32.bat'
if (-not (Test-Path -LiteralPath $vsvars -PathType Leaf)) {
    throw "Visual C++ 2008 environment script missing: $vsvars"
}

New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
New-Item -ItemType Directory -Force -Path $homeDir | Out-Null

$testExe = Join-Path $buildDir 'renderer-backends-test.exe'
$cmdFile = Join-Path $buildDir 'build-renderer-backends-test.cmd'

$sources = @(
    (Join-Path $PSScriptRoot 'renderer-backends-test.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndShared\rbSharedState.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndShared\rbImageUtils.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndShared\rbProceduralMesh.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndShared\rbD3DCompiler.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndVulkan\vk_loader.cpp')
    (Join-Path $repoRoot 'code\renderer\backEndMetal\mtl_msl_validator.cpp')
    (Join-Path $repoRoot 'code\renderer\rVertexBuffer.cpp')
    (Join-Path $repoRoot 'code\shared\ast_input.cpp')
    (Join-Path $repoRoot 'code\shared\autoCvar.cpp')
    (Join-Path $repoRoot 'code\shared\calcTBN.cpp')
    (Join-Path $repoRoot 'code\shared\str.cpp')
    (Join-Path $repoRoot 'code\math\matrix.cpp')
    (Join-Path $repoRoot 'code\math\vec3.cpp')
)
$quotedSources = ($sources | ForEach-Object { '"' + $_ + '"' }) -join ' '
$codeInc = Join-Path $repoRoot 'code'

$commands = @(
    '@echo off'
    'setlocal DisableDelayedExpansion'
    ('set "TEMP={0}"' -f $tmpDir)
    ('set "TMP={0}"' -f $tmpDir)
    ('call "{0}"' -f $vsvars)
    'if errorlevel 1 exit /b %errorlevel%'
    ('cl /nologo /EHsc /MT /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I"{0}" /Fo"{1}\\" /Fe"{2}" {3} user32.lib' -f $codeInc, $tmpDir, $testExe, $quotedSources)
    'exit /b %errorlevel%'
)
Set-Content -LiteralPath $cmdFile -Value $commands -Encoding Default

function Invoke-BoundedProcess {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string]$Arguments,
        [Parameter(Mandatory = $true)][string]$WorkingDirectory,
        [int]$TimeoutMs = 45000
    )
    $p = Start-Process -FilePath $FilePath -ArgumentList $Arguments -WorkingDirectory $WorkingDirectory -NoNewWindow -PassThru
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutMs)) {
        taskkill /PID $p.Id /T /F | Out-Null
        throw "Process '$FilePath $Arguments' timed out after $($TimeoutMs / 1000)s"
    }
    $p.WaitForExit()
    return $p.ExitCode
}

Write-Host '=== [1/2] Building and running C++ cross-backend unit & shader verification fixture ==='
$buildCode = Invoke-BoundedProcess -FilePath $env:ComSpec -Arguments ('/d /s /c "{0}"' -f $cmdFile) -WorkingDirectory $buildDir -TimeoutMs 60000
if ($buildCode -ne 0) {
    throw "Failed to compile renderer-backends-test.exe (exit code $buildCode)"
}

$unitCode = Invoke-BoundedProcess -FilePath $testExe -Arguments ('"{0}" "{1}"' -f $baseQioDir, $systemDir) -WorkingDirectory $repoRoot -TimeoutMs 45000
if ($unitCode -ne 0) {
    throw "renderer-backends-test.exe reported failure (exit code $unitCode)"
}

if ($SkipLiveEngineRuns) {
    exit 0
}

Write-Host '=== [2/2] Running bounded live qio.exe verification passes on 20kdm2 ==='
$qioExe = Join-Path $gameDir 'qio.exe'
$liveRuns = @(
    @{ Name = 'NULL';              BackEnd = 'NULL';   Extra = '';                                                            ExpectShot = $false }
    @{ Name = 'DX10';              BackEnd = 'DX10';   Extra = '';                                                            ExpectShot = $true  }
    @{ Name = 'DX11_Bloom';        BackEnd = 'DX11';   Extra = '+set rb_forceBloom 1';                                        ExpectShot = $true  }
    @{ Name = 'DX11_StencilLight'; BackEnd = 'DX11';   Extra = '+set rf_enableMultipassRendering 1 +set rf_shadows 1';        ExpectShot = $true  }
    @{ Name = 'Vulcan_ShadowMap';  BackEnd = 'Vulcan'; Extra = '+set rf_enableMultipassRendering 1 +set rf_shadows 2';        ExpectShot = $true  }
    @{ Name = 'Vulkan_Bloom';      BackEnd = 'Vulkan'; Extra = '+set rb_forceBloom 1';                                        ExpectShot = $true  }
    @{ Name = 'Metal';             BackEnd = 'Metal';  Extra = '';                                                            ExpectShot = $true  }
)

foreach ($run in $liveRuns) {
    $shotName = "regress_$($run.Name.ToLowerInvariant())"
    $shotPath = Join-Path $homeDir ("baseqio\screenshots\{0}.tga" -f $shotName)
    if (Test-Path -LiteralPath $shotPath) {
        Remove-Item -Force -LiteralPath $shotPath
    }
    $action = if ($run.ExpectShot) { "wait 70; screenshot $shotName; wait 10; quit" } else { "wait 40; quit" }
    $argStr = "+set viewlog 0 +set logfile 2 +set fs_homepath `"$homeDir`" +set r_fullscreen 0 +set in_nograb 1 +set r_backEnd $($run.BackEnd) $($run.Extra) +set activeAction `"$action`" +map 20kdm2"

    $exitCode = Invoke-BoundedProcess -FilePath $qioExe -Arguments $argStr -WorkingDirectory $gameDir -TimeoutMs 35000
    if ($exitCode -ne 0) {
        throw "Live qio.exe run [$($run.Name)] exited with non-zero code $exitCode"
    }

    if ($run.ExpectShot) {
        if (-not (Test-Path -LiteralPath $shotPath -PathType Leaf)) {
            throw "Live qio.exe run [$($run.Name)] did not produce screenshot: $shotPath"
        }
        $bytes = [IO.File]::ReadAllBytes($shotPath)
        if ($bytes.Length -ne 921618) {
            throw "Unexpected TGA screenshot size for [$($run.Name)]: $($bytes.Length) bytes (expected 921618)"
        }
        $nonZeroSamples = 0
        for ($idx = 18; $idx -lt $bytes.Length; $idx += 97) {
            if ($bytes[$idx] -gt 8) { $nonZeroSamples++ }
        }
        if ($nonZeroSamples -lt 100) {
            throw "Screenshot for [$($run.Name)] appears blank/black (nonZeroSamples=$nonZeroSamples)"
        }
        Write-Host ("PASS live qio.exe [{0}] (r_backEnd={1}): 640x480 TGA verified ({2} lit samples)" -f $run.Name, $run.BackEnd, $nonZeroSamples)
    } else {
        Write-Host ("PASS live qio.exe [{0}] (r_backEnd={1}): headless map load & frame loop exited cleanly" -f $run.Name, $run.BackEnd)
    }
}

Write-Host 'ALL CROSS-BACKEND RENDERER VERIFICATION CHECKS PASSED.'
