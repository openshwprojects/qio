<#
.SYNOPSIS
Measure fresh-process startup of a map with the current Qio runtime settings.
.DESCRIPTION
Starts three visible, sequential game processes by default. Each run has its own
home directory and console log under build/profiles. Qio reads the existing
game/baseqio/qioconfig.cfg; this Windows engine does not search fs_homepath for
input files. A copy of the input config is saved with the measurement metadata.
The original configuration and previous measurements are never overwritten.

An instrumented build writes trace.tsv when QIO_STARTUP_PROFILE is set. The
first_active_frame trace marker is the startup endpoint; process elapsed time
also includes one command-buffer wait after activation and normal shutdown by
default. ActiveAction can select a longer post-activation sequence explicitly.
NoTrace disables instrumentation for comparison while retaining the same settings.
This measures fresh processes, not a deliberately cold operating-system file cache.
Developer logging is disabled by default; the buffered logfile records readiness.
Use -Developer 1 -Logfile 2 to reproduce the earlier diagnostic launch settings.
.PARAMETER Map
Map name or relative map path, without the maps/ prefix or file extension.
Defaults to 20kdm2. Use letters, digits, underscores, hyphens, and forward slashes
between path segments; the maximum length is 128 characters.
.PARAMETER Dedicated
Run a windowless dedicated server ("+set dedicated 1 +set viewlog 0") instead of
the client. No game, console or dialog window is created, so runs do not appear
on the desktop. Only server-side loading is measured: collision, physics, entity
spawning and game logic, without the renderer, textures or player spawn (no
client connects). The endpoint is the server_ready trace marker at the end of
SV_SpawnServer; ActiveAction commands run after the map has loaded.
.PARAMETER Label
Output batch label. Defaults to the selected map, with path separators replaced
by underscores. An explicit label overrides that default.
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -Map q3dm6
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -Map cqb_ds_b3 -Dedicated
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -Map q3dm6 -Label q3dm6-baseline -NoTrace
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -RunCount 3 -Label baseline -NoTrace
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -Label diagnostic -Developer 1 -Logfile 2
.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/profile-startup.ps1 -PrepareOnly
#>
[CmdletBinding()]
param(
    [ValidateRange(1, 100)]
    [int]$RunCount = 3,
    [ValidatePattern('^[a-zA-Z0-9_-]+$')]
    [string]$Label = '20kdm2',
    [ValidateRange(1, 600)]
    [int]$TimeoutSeconds = 120,
    [ValidateSet(0, 1)]
    [int]$Developer = 0,
    [ValidateSet(1, 2)]
    [int]$Logfile = 1,
    [ValidatePattern('^[^"\r\n]*$')]
    [string]$ActiveAction = 'echo QIO_PROFILE_READY; wait 1; quit',
    [ValidatePattern('^[^\r\n]*$')]
    [string]$ExtraStartupCommands = '',
    [switch]$NoTrace,
    [switch]$Dedicated,
    [switch]$PrepareOnly,
    [switch]$PassThru,
    [ValidateLength(1, 128)]
    [ValidatePattern('\A[a-zA-Z0-9_-]+(?:/[a-zA-Z0-9_-]+)*\z')]
    [string]$Map = '20kdm2'
)

$ErrorActionPreference = 'Stop'
if (-not $PSBoundParameters.ContainsKey('Label')) {
    $Label = $Map.Replace('/', '_')
}
$repoRoot = Split-Path -Parent $PSScriptRoot
$gameDirectory = Join-Path $repoRoot 'game'
$executable = Join-Path $gameDirectory 'qio.exe'
$configSource = Join-Path $gameDirectory 'baseqio\qioconfig.cfg'
foreach ($requiredFile in @($executable, $configSource)) {
    if (-not (Test-Path -LiteralPath $requiredFile -PathType Leaf)) {
        throw "Required file missing: $requiredFile"
    }
}
if ($repoRoot -match '["\r\n]') {
    throw 'The repository path must not contain quotes or newlines.'
}

$batchName = '{0}-{1}-{2}' -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'), $Label, ([Guid]::NewGuid().ToString('N').Substring(0, 8))
$batchDirectory = Join-Path $repoRoot ('build\profiles\' + $batchName)
New-Item -ItemType Directory -Path $batchDirectory | Out-Null
$configSnapshot = Join-Path $batchDirectory 'qioconfig.input.cfg'
Copy-Item -LiteralPath $configSource -Destination $configSnapshot
$endpointMarker = if ($Dedicated) { 'server_ready' } else { 'first_active_frame' }
$metadata = [ordered]@{
    map = $Map
    dedicated = $Dedicated.IsPresent
    label = $Label
    traceEnabled = -not $NoTrace.IsPresent
    preparationOnly = $PrepareOnly.IsPresent
    runCount = $RunCount
    timeoutSeconds = $TimeoutSeconds
    developer = $Developer
    logfile = $Logfile
    activeAction = $ActiveAction
    extraStartupCommands = $ExtraStartupCommands
    configurationSource = $configSource
    configurationSha256 = (Get-FileHash -LiteralPath $configSnapshot -Algorithm SHA256).Hash
    executable = $executable
    executableSha256 = (Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
    executableLastWriteUtc = (Get-Item -LiteralPath $executable).LastWriteTimeUtc.ToString('o')
    endpoint = '{0} in trace.tsv; processElapsedMs includes post-activation waits and shutdown' -f $endpointMarker
    cachePolicy = 'fresh process; operating-system file cache is not cleared'
}
$metadata | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $batchDirectory 'metadata.json') -Encoding UTF8
$results = New-Object System.Collections.Generic.List[object]
Write-Host "Profile output: $batchDirectory"

for ($runIndex = 1; $runIndex -le $RunCount; $runIndex++) {
    $runDirectory = Join-Path $batchDirectory ('run-{0:d2}' -f $runIndex)
    $homeDirectory = Join-Path $runDirectory 'home'
    $homeGameDirectory = Join-Path $homeDirectory 'baseqio'
    New-Item -ItemType Directory -Path $homeGameDirectory | Out-Null
    $traceFile = Join-Path $runDirectory 'trace.tsv'
    $consoleLog = Join-Path $homeGameDirectory 'qconsole.log'

    $startInfo = New-Object System.Diagnostics.ProcessStartInfo
    $startInfo.FileName = $executable
    $startInfo.WorkingDirectory = $gameDirectory
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $Dedicated.IsPresent
    $startInfo.WindowStyle = if ($Dedicated) { [System.Diagnostics.ProcessWindowStyle]::Hidden } else { [System.Diagnostics.ProcessWindowStyle]::Normal }
    if ($Dedicated) {
        # No client, so activeAction never fires: queue its commands after the
        # synchronous devmap. "viewlog 0" keeps the log console hidden.
        $afterLoad = (@($ActiveAction -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ }) | ForEach-Object { '+' + $_ }) -join ' '
        $startInfo.Arguments = '+set fs_homepath "{0}" +set dedicated 1 +set viewlog 0 +set com_hunkMegs 256 +set logfile {1} +set developer {2} +set net_ip 127.0.0.1 {3} +devmap {4} {5}' -f $homeDirectory.Replace('\', '/'), $Logfile, $Developer, $ExtraStartupCommands, $Map, $afterLoad
    } else {
    # Cbuf_Execute accepts the final command without a trailing newline.
    $startInfo.Arguments = '+set fs_homepath "{0}" +set r_fullscreen 0 +set r_mode 6 +set r_backEnd GL +set com_hunkMegs 256 +set logfile {1} +set developer {2} +set net_ip 127.0.0.1 +set activeAction "{3}" {4} +devmap {5}' -f $homeDirectory.Replace('\', '/'), $Logfile, $Developer, $ActiveAction, $ExtraStartupCommands, $Map
    }
    if ($NoTrace) {
        $startInfo.EnvironmentVariables.Remove('QIO_STARTUP_PROFILE')
    } else {
        $startInfo.EnvironmentVariables['QIO_STARTUP_PROFILE'] = $traceFile
    }
    $startInfo.Arguments | Set-Content -LiteralPath (Join-Path $runDirectory 'arguments.txt') -Encoding UTF8
    if ($PrepareOnly) { continue }
    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $startInfo
    $startedAtUtc = [DateTime]::UtcNow
    $timer = [System.Diagnostics.Stopwatch]::StartNew()
    $timedOut = $false
    $processId = $null
    $exitCode = $null
    $processCpuMs = $null
    $launchError = $null
    try {
        Write-Host ('Starting run {0}/{1}...' -f $runIndex, $RunCount)
        if (-not $process.Start()) { throw 'Qio process did not start.' }
        $processId = $process.Id
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            $timedOut = $true
            # Only terminate this exact process instance; leave other game sessions alone.
            if (-not $process.HasExited) { $process.Kill() }
            $process.WaitForExit()
        }
        $exitCode = $process.ExitCode
        $processCpuMs = [Math]::Round($process.TotalProcessorTime.TotalMilliseconds, 3)
    } catch {
        $launchError = $_.Exception.Message
        if ($processId -and -not $process.HasExited) {
            $process.Kill()
            $process.WaitForExit()
        }
    } finally {
        $timer.Stop()
        $process.Dispose()
    }

    $ready = $false
    if (Test-Path -LiteralPath $consoleLog -PathType Leaf) {
        $ready = [bool](Select-String -LiteralPath $consoleLog -Pattern '^QIO_PROFILE_READY\s*$' -Quiet)
    }
    $endpointMs = $null
    if (-not $NoTrace -and (Test-Path -LiteralPath $traceFile -PathType Leaf)) {
        foreach ($traceLine in [IO.File]::ReadLines($traceFile)) {
            $fields = $traceLine.Split([char]9)
            if ($fields.Count -ge 4 -and $fields[0] -eq 'mark' -and $fields[3] -eq $endpointMarker) {
                $endpointMs = [double]::Parse($fields[1], [Globalization.CultureInfo]::InvariantCulture)
                break
            }
        }
    }
    $result = [pscustomobject][ordered]@{
        run = $runIndex
        startedAtUtc = $startedAtUtc.ToString('o')
        processId = $processId
        exitCode = $exitCode
        timedOut = $timedOut
        readyInConsoleLog = $ready
        dedicated = $Dedicated.IsPresent
        firstActiveFrameMs = $(if ($Dedicated) { $null } else { $endpointMs })
        serverReadyMs = $(if ($Dedicated) { $endpointMs } else { $null })
        processElapsedMs = [Math]::Round($timer.Elapsed.TotalMilliseconds, 3)
        processCpuMs = $processCpuMs
        launchError = $launchError
        traceEnabled = -not $NoTrace.IsPresent
        runDirectory = $runDirectory
        consoleLog = $consoleLog
        traceFile = $(if ($NoTrace) { $null } else { $traceFile })
    }
    $results.Add($result)
    $result | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $runDirectory 'result.json') -Encoding UTF8
    $results | Export-Csv -LiteralPath (Join-Path $batchDirectory 'summary.csv') -NoTypeInformation -Encoding UTF8
    $results.ToArray() | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $batchDirectory 'summary.json') -Encoding UTF8
    Write-Host ('Run {0}: ready={1}, {2}={3} ms, process={4} ms, exit={5}, timeout={6}' -f $runIndex, $ready, $endpointMarker, $endpointMs, $result.processElapsedMs, $exitCode, $timedOut)
    if ($launchError) { Write-Warning $launchError }
}

if ($PrepareOnly) {
    Write-Host "Prepared $RunCount runs without launching Qio: $batchDirectory"
    return
}
if ($PassThru) {
    $results.ToArray()
} else {
    $results | Format-Table run, readyInConsoleLog, firstActiveFrameMs, serverReadyMs, processElapsedMs, exitCode, timedOut -AutoSize
}
Write-Host "Saved measurements: $batchDirectory"
if (@($results | Where-Object { $_.timedOut -or $_.launchError -or $_.exitCode -ne 0 -or -not $_.readyInConsoleLog -or ($_.traceEnabled -and $null -eq $(if ($_.dedicated) { $_.serverReadyMs } else { $_.firstActiveFrameMs })) }).Count -gt 0) {
    throw 'At least one startup run failed or did not reach the required startup markers. Inspect summary.csv and the per-run console logs.'
}
