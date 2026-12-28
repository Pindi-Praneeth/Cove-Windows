# Isolated process metrics. Same-run short comparison plus five-minute current idle.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$Report,[string]$Baseline='')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
function Measure-Cove([string]$Target,[int]$Seconds,[string]$Mode,[bool]$Counters) {
    $exe=(Resolve-Path -LiteralPath $Target).Path
    $counterPath=Join-Path ([IO.Path]::GetTempPath()) ("CovePerf-"+[guid]::NewGuid().ToString('N')+".json")
    $old=$env:COVE_VERIFY_PERF_COUNTERS
    $env:COVE_VERIFY_PERF_COUNTERS=$counterPath
    $proc=Start-Process -FilePath $exe -ArgumentList $Mode -PassThru
    try {
        Start-Sleep -Seconds 24
        $proc.Refresh()
        if($proc.HasExited){throw "Idle fixture exited before sampling: $($proc.ExitCode)"}
        $clock=[Diagnostics.Stopwatch]::StartNew()
        $cpu0=$proc.TotalProcessorTime.TotalSeconds
        $previous=$cpu0;$last=0.0;$peak=0.0
        $samples=[Collections.Generic.List[object]]::new()
        $samples.Add([pscustomobject]@{time=0.0;ws=$proc.WorkingSet64;private=$proc.PrivateMemorySize64;handles=$proc.HandleCount})
        while($clock.Elapsed.TotalSeconds -lt $Seconds){
            Start-Sleep -Milliseconds 1000
            $proc.Refresh()
            if($proc.HasExited){throw "Idle fixture exited during sampling: $($proc.ExitCode)"}
            $now=$clock.Elapsed.TotalSeconds;$cpu=$proc.TotalProcessorTime.TotalSeconds
            $peak=[Math]::Max($peak,100*($cpu-$previous)/($now-$last))
            $previous=$cpu;$last=$now
            $samples.Add([pscustomobject]@{time=$now;ws=$proc.WorkingSet64;private=$proc.PrivateMemorySize64;handles=$proc.HandleCount})
        }
        if(!$proc.WaitForExit(18000)){throw 'Idle fixture did not exit within its test deadline.'}
        if($proc.ExitCode -ne 0){throw "Idle fixture failed: $($proc.ExitCode)"}
        $first=$samples[0];$end=$samples[$samples.Count-1]
        $render=$null
        if($Counters){
            if(!(Test-Path -LiteralPath $counterPath)){throw 'Missing verification render counters'}
            $render=Get-Content -LiteralPath $counterPath -Raw | ConvertFrom-Json
        }
        [ordered]@{
            fixture=$Mode; warmup_seconds=24; sampled_seconds=[Math]::Round($last,3); samples=$samples.Count
            process_cpu_seconds_delta=[Math]::Round($previous-$cpu0,4)
            single_logical_core_equivalent_percent=[Math]::Round(100*($previous-$cpu0)/$last,3)
            peak_one_second_core_percent=[Math]::Round($peak,3)
            working_set_mib_start=[Math]::Round($first.ws/1MB,2)
            working_set_mib_end=[Math]::Round($end.ws/1MB,2)
            working_set_mib_peak=[Math]::Round(($samples.ws|Measure-Object -Maximum).Maximum/1MB,2)
            private_committed_mib_start=[Math]::Round($first.private/1MB,2)
            private_committed_mib_end=[Math]::Round($end.private/1MB,2)
            private_committed_mib_peak=[Math]::Round(($samples.private|Measure-Object -Maximum).Maximum/1MB,2)
            handles_start=$first.handles;handles_end=$end.handles;handles_peak=($samples.handles|Measure-Object -Maximum).Maximum
            render_counters_from_launch=$render;gpu='not measured on hosted virtual runner'
            natural_exit_code=$proc.ExitCode
        }
    }finally{
        if(!$proc.HasExited){$proc.Kill();$proc.WaitForExit(10000)|Out-Null}
        $proc.Dispose()
        $env:COVE_VERIFY_PERF_COUNTERS=$old
        if(Test-Path -LiteralPath $counterPath){Remove-Item -LiteralPath $counterPath -Force}
    }
}
$base=$null
if($Baseline){$base=Measure-Cove $Baseline 6 '--verify-idle-perf' $false}
$current=Measure-Cove $Executable 6 '--verify-idle-perf' $true
$long=Measure-Cove $Executable 300 '--verify-idle-perf-long' $true
$cpuInfo=Get-CimInstance Win32_Processor -ErrorAction SilentlyContinue | Select-Object -First 1 Name,NumberOfCores,NumberOfLogicalProcessors
$result=[ordered]@{
    environment='Windows CI VM; isolated pinned island, same runner for short comparison; no real integrations'
    cpu=$cpuInfo; os=[Environment]::OSVersion.VersionString; logical_processors=[Environment]::ProcessorCount
    previous_044_short=$base; current_050_short=$current; current_050_five_minute=$long
    comparison=if($base){'Matched runner and six-second measurement of verified 0.4.4 vs 0.5.0; variation and warmup remain; not physical hardware'}else{'Previous artifact unavailable; no matched comparison'}
    limitations='Render counts are from launch including warmup, host second ticks are not all timer wakes; GPU, physical frame pacing and battery draw are not measured.'
}
$json=$result|ConvertTo-Json -Depth 8
$json | Set-Content -LiteralPath $Report -Encoding utf8
Write-Output $json
