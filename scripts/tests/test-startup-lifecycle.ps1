<#
.SYNOPSIS
Verify local map loading, a second map load, and vid_restart in one Qio process.
.DESCRIPTION
Requires a built runtime with startup instrumentation and desktop graphics access.
Uses the profiling harness to load 20kdm2, load it again, restart video, and quit.
Readiness markers must occur exactly once in order, and the trace must contain
two server starts, three renderer initializations, and three cgame initializations.
The first local load reuses the initial renderer; the second load and vid_restart
must each rebuild it. Each phase waits five command-buffer frames after activation.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-startup-lifecycle.ps1
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-startup-lifecycle.ps1 -PrepareOnly
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-startup-lifecycle.ps1 -VerifyRunDirectory build/profiles/<batch>/run-01
#>
[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(ParameterSetName = 'Run')]
    [ValidateRange(1, 600)]
    [int]$TimeoutSeconds = 180,
    [Parameter(ParameterSetName = 'Run')]
    [switch]$PrepareOnly,
    [Parameter(Mandatory = $true, ParameterSetName = 'Verify')]
    [string]$VerifyRunDirectory
)

$ErrorActionPreference = 'Stop'
if ($PSCmdlet.ParameterSetName -eq 'Verify') {
    $resultFile = Join-Path $VerifyRunDirectory 'result.json'
    $results = @([IO.File]::ReadAllText([IO.Path]::GetFullPath($resultFile)) | ConvertFrom-Json)
} else {
    $profileScript = Join-Path $PSScriptRoot '..\profile-startup.ps1'
    # Startup +set keeps each quoted script in a single argument. During play,
    # Cvar_Set_f joins all remaining arguments, so "set activeAction vstr NAME"
    # stores the two-token command correctly without nested command-line quotes.
    $profileParameters = @{
        RunCount = 1
        Label = 'lifecycle'
        TimeoutSeconds = $TimeoutSeconds
        ActiveAction = 'echo QIO_FIRST_READY; wait 5; set activeAction vstr qio_phase2; devmap 20kdm2'
        ExtraStartupCommands = '+set qio_phase2 "echo QIO_SECOND_READY; wait 5; set activeAction vstr qio_phase3; vid_restart" +set qio_phase3 "echo QIO_THIRD_READY; wait 5; echo QIO_PROFILE_READY; quit"'
        PassThru = $true
        PrepareOnly = $PrepareOnly.IsPresent
    }
    $results = @(& $profileScript @profileParameters)
    if ($PrepareOnly) { return }
}
if ($results.Count -ne 1) { throw "Expected one lifecycle run, received $($results.Count)." }
$result = $results[0]
$failures = New-Object System.Collections.Generic.List[string]
if ($result.timedOut) { $failures.Add('The game timed out.') }
if ($result.launchError) { $failures.Add("Launch failed: $($result.launchError)") }
if ($null -eq $result.exitCode -or $result.exitCode -ne 0) { $failures.Add("Exit code was $($result.exitCode), expected 0.") }
if (-not $result.readyInConsoleLog) { $failures.Add('The profiler did not record final readiness.') }
if ($null -eq $result.firstActiveFrameMs) { $failures.Add('No first active frame was recorded.') }

$expectedMarkers = @('QIO_FIRST_READY', 'QIO_SECOND_READY', 'QIO_THIRD_READY', 'QIO_PROFILE_READY')
$markers = @()
if (Test-Path -LiteralPath $result.consoleLog -PathType Leaf) {
    $consoleText = [IO.File]::ReadAllText($result.consoleLog)
    $markers = @([regex]::Matches($consoleText, '(?m)^QIO_(?:FIRST|SECOND|THIRD|PROFILE)_READY[ \t\r]*$') | ForEach-Object { $_.Value.Trim() })
    if (($markers -join ',') -cne ($expectedMarkers -join ',')) {
        $failures.Add("Expected each readiness marker once in order; observed: $($markers -join ', ').")
    }
} else {
    $failures.Add("Console log missing: $($result.consoleLog)")
}

$expectedScopes = [ordered]@{ 'SV_SpawnServer' = 2; 'Renderer.Init' = 3; 'CL_InitCGame' = 3 }
$scopeCounts = [ordered]@{}
foreach ($name in $expectedScopes.Keys) { $scopeCounts[$name] = 0 }
if ($result.traceFile -and (Test-Path -LiteralPath $result.traceFile -PathType Leaf)) {
    foreach ($line in [IO.File]::ReadLines($result.traceFile)) {
        $fields = $line.Split([char]9)
        if ($fields.Count -ne 4) {
            $failures.Add('Malformed startup trace row.')
            break
        }
        if ($fields[0] -eq 'scope' -and $scopeCounts.Contains($fields[3])) {
            $scopeCounts[$fields[3]]++
        }
    }
    foreach ($name in $expectedScopes.Keys) {
        if ($scopeCounts[$name] -ne $expectedScopes[$name]) {
            $failures.Add("${name}: expected $($expectedScopes[$name]) calls, observed $($scopeCounts[$name]).")
        }
    }
} else {
    $failures.Add("Startup trace missing: $($result.traceFile)")
}

$validation = [pscustomobject][ordered]@{
    passed = $failures.Count -eq 0
    runDirectory = $result.runDirectory
    markers = $markers
    scopeCounts = $scopeCounts
    exitCode = $result.exitCode
    timedOut = $result.timedOut
    failures = $failures.ToArray()
}
$validationFile = Join-Path $result.runDirectory 'lifecycle-validation.json'
$validation | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $validationFile -Encoding UTF8
if ($failures.Count) {
    throw "Startup lifecycle regression failed: $($failures -join ' ') See $validationFile"
}
Write-Host 'PASS: initial 20kdm2 load, second load, and vid_restart reached active play exactly once in order.'
Write-Host 'PASS: server starts=2, renderer initializations=3, cgame initializations=3; clean exit without timeout.'
Write-Host "Validation saved: $validationFile"
$validation
