<#
.SYNOPSIS
Verify that CM reads a BSP once per map load and reuses it for inline models.
.DESCRIPTION
Requires an instrumented runtime and desktop graphics access. Loads cqb_sptest,
reloads it with devmap, changes to cqb_ds_b3, restarts video, and quits. Each
server load must contain exactly one CM.BSP.LoadFile scope and multiple
CM.BSP.BuildSubModel scopes. Video restart must not reload the collision BSP.
Results, logs, traces, and validation are saved under build/profiles.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-cm-bsp-cache.ps1
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-cm-bsp-cache.ps1 -PrepareOnly
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/tests/test-cm-bsp-cache.ps1 -VerifyRunDirectory build/profiles/<batch>/run-01
#>
[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(ParameterSetName = 'Run')]
    [ValidateRange(1, 600)]
    [int]$TimeoutSeconds = 600,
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
    # Startup +set preserves each quoted script. During play, set joins its
    # remaining arguments, so activeAction can invoke the next named script.
    $profileParameters = @{
        RunCount = 1
        Map = 'cqb_sptest'
        Label = 'cm-bsp-cache'
        TimeoutSeconds = $TimeoutSeconds
        ActiveAction = 'echo QIO_CM_FIRST_READY; wait 5; set activeAction vstr qio_cm_phase2; devmap cqb_sptest'
        ExtraStartupCommands = '+set qio_cm_phase2 "echo QIO_CM_SECOND_READY; wait 5; set activeAction vstr qio_cm_phase3; devmap cqb_ds_b3" +set qio_cm_phase3 "echo QIO_CM_CHANGED_READY; wait 5; set activeAction vstr qio_cm_phase4; vid_restart" +set qio_cm_phase4 "echo QIO_CM_VIDEO_READY; wait 5; echo QIO_PROFILE_READY; quit"'
        PassThru = $true
        PrepareOnly = $PrepareOnly.IsPresent
    }
    $results = @(& $profileScript @profileParameters)
    if ($PrepareOnly) { return }
}
if ($results.Count -ne 1) { throw "Expected one CM cache lifecycle run, received $($results.Count)." }
$result = $results[0]
$failures = New-Object System.Collections.Generic.List[string]
if ($result.timedOut) { $failures.Add('The game timed out.') }
if ($result.launchError) { $failures.Add("Launch failed: $($result.launchError)") }
if ($null -eq $result.exitCode -or $result.exitCode -ne 0) { $failures.Add("Exit code was $($result.exitCode), expected 0.") }
if (-not $result.readyInConsoleLog) { $failures.Add('The profiler did not record final readiness.') }
if ($null -eq $result.firstActiveFrameMs) { $failures.Add('No first active frame was recorded.') }

$expectedMarkers = @('QIO_CM_FIRST_READY', 'QIO_CM_SECOND_READY', 'QIO_CM_CHANGED_READY', 'QIO_CM_VIDEO_READY', 'QIO_PROFILE_READY')
$markers = @()
if ($result.consoleLog -and (Test-Path -LiteralPath $result.consoleLog -PathType Leaf)) {
    $consoleText = [IO.File]::ReadAllText($result.consoleLog)
    $markers = @([regex]::Matches($consoleText, '(?m)^QIO_(?:CM_(?:FIRST|SECOND|CHANGED|VIDEO)|PROFILE)_READY[ \t\r]*$') | ForEach-Object { $_.Value.Trim() })
    if (($markers -join ',') -cne ($expectedMarkers -join ',')) {
        $failures.Add("Expected each readiness marker once in order; observed: $($markers -join ', ').")
    }
} else {
    $failures.Add("Console log missing: $($result.consoleLog)")
}

$scopes = New-Object System.Collections.Generic.List[object]
if ($result.traceFile -and (Test-Path -LiteralPath $result.traceFile -PathType Leaf)) {
    $lineNumber = 0
    foreach ($line in [IO.File]::ReadLines($result.traceFile)) {
        $lineNumber++
        $fields = $line.Split([char]9)
        [long]$startMs = 0
        [long]$durationMs = 0
        if ($fields.Count -ne 4 -or
            -not [long]::TryParse($fields[1], [ref]$startMs) -or
            -not [long]::TryParse($fields[2], [ref]$durationMs) -or
            $startMs -lt 0 -or $durationMs -lt 0) {
            $failures.Add("Malformed startup trace row $lineNumber.")
            break
        }
        if ($fields[0] -eq 'scope') {
            $scopes.Add([pscustomobject]@{
                name = $fields[3]
                startMs = $startMs
                durationMs = $durationMs
                endMs = $startMs + $durationMs
            })
        }
    }
} else {
    $failures.Add("Startup trace missing: $($result.traceFile)")
}

$serverLoads = @($scopes | Where-Object { $_.name -eq 'SV_SpawnServer' } | Sort-Object startMs)
$cgameInitializations = @($scopes | Where-Object { $_.name -eq 'CL_InitCGame' }).Count
$bspLoads = @($scopes | Where-Object { $_.name.StartsWith('CM.BSP.LoadFile ', [StringComparison]::Ordinal) } | Sort-Object startMs)
$modelBuilds = @($scopes | Where-Object { $_.name -eq 'CM.BSP.BuildSubModel' })
$expectedMaps = @('cqb_sptest', 'cqb_sptest', 'cqb_ds_b3')
if ($serverLoads.Count -ne 3) { $failures.Add("Expected three server map loads, observed $($serverLoads.Count).") }
if ($cgameInitializations -ne 4) { $failures.Add("Expected four cgame initializations including vid_restart, observed $cgameInitializations.") }
if ($bspLoads.Count -ne 3) { $failures.Add("Expected three BSP file loads in total, observed $($bspLoads.Count).") }
$expectedLoadNames = @($expectedMaps | ForEach-Object { "CM.BSP.LoadFile $_" })
if ((@($bspLoads | ForEach-Object { $_.name }) -join ',') -cne ($expectedLoadNames -join ',')) {
    $failures.Add('BSP file loads did not match the initial map, same-map reload, and changed map in order.')
}

$phases = New-Object System.Collections.Generic.List[object]
for ($phaseIndex = 0; $phaseIndex -lt $serverLoads.Count; $phaseIndex++) {
    $server = $serverLoads[$phaseIndex]
    $phaseLoads = @($bspLoads | Where-Object { $_.startMs -ge $server.startMs -and $_.endMs -le $server.endMs })
    $phaseBuilds = @($modelBuilds | Where-Object { $_.startMs -ge $server.startMs -and $_.endMs -le $server.endMs })
    if ($phaseLoads.Count -ne 1) {
        $failures.Add("Server load $($phaseIndex + 1): expected one BSP file load, observed $($phaseLoads.Count).")
    }
    if ($phaseBuilds.Count -le 1) {
        $failures.Add("Server load $($phaseIndex + 1): expected multiple inline model builds, observed $($phaseBuilds.Count).")
    }
    if ($phaseLoads.Count -eq 1 -and @($phaseBuilds | Where-Object { $_.startMs -lt $phaseLoads[0].endMs }).Count) {
        $failures.Add("Server load $($phaseIndex + 1): an inline model build preceded completion of the cached BSP load.")
    }
    $phases.Add([pscustomobject][ordered]@{
        serverLoad = $phaseIndex + 1
        map = $(if ($phaseIndex -lt $expectedMaps.Count) { $expectedMaps[$phaseIndex] } else { $null })
        serverStartMs = $server.startMs
        serverDurationMs = $server.durationMs
        bspFileLoadCount = $phaseLoads.Count
        bspFileLoadMs = ($phaseLoads | Measure-Object -Property durationMs -Sum).Sum
        inlineModelBuildCount = $phaseBuilds.Count
        inlineModelBuildMs = ($phaseBuilds | Measure-Object -Property durationMs -Sum).Sum
    })
}
# Every collision event must belong to exactly one server load. In particular,
# events during the final renderer restart must fail this check.
foreach ($event in @($bspLoads) + @($modelBuilds)) {
    $owners = @($serverLoads | Where-Object { $event.startMs -ge $_.startMs -and $event.endMs -le $_.endMs })
    if ($owners.Count -ne 1) {
        $failures.Add("$($event.name) at $($event.startMs) ms belongs to $($owners.Count) server loads; expected exactly one.")
    }
}

$validation = [pscustomobject][ordered]@{
    passed = $failures.Count -eq 0
    runDirectory = $result.runDirectory
    markers = $markers
    serverLoadCount = $serverLoads.Count
    cgameInitializationCount = $cgameInitializations
    bspFileLoadCount = $bspLoads.Count
    inlineModelBuildCount = $modelBuilds.Count
    phases = $phases.ToArray()
    exitCode = $result.exitCode
    timedOut = $result.timedOut
    failures = $failures.ToArray()
}
$validationFile = Join-Path $result.runDirectory 'cm-bsp-cache-validation.json'
$validation | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $validationFile -Encoding UTF8
if ($failures.Count) {
    throw "CM BSP cache regression failed: $($failures -join ' ') See $validationFile"
}
Write-Host 'PASS: initial load, same-map reload, map change, and vid_restart reached active play exactly once in order.'
Write-Host "PASS: one BSP file load per server load, $($modelBuilds.Count) inline model builds, no extra collision loads on vid_restart; clean exit without timeout."
Write-Host "Validation saved: $validationFile"
$validation
