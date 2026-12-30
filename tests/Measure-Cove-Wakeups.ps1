# External benchmark only. No collector ships with or starts alongside Cove.
[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][int]$ProcessId,
 [ValidateRange(3,300)][int]$Seconds=60,
 [string]$OutputPath
)
$ErrorActionPreference='Stop'
$p=Get-Process -Id $ProcessId
$prefix=$p.ProcessName
if($prefix -match '[\\()*/]'){throw 'Unsupported process counter name'}
$begin=$p.TotalProcessorTime.TotalMilliseconds
$start=$p.StartTime
$clock=[Diagnostics.Stopwatch]::StartNew()
$paths=@("\Thread($prefix*)\Context Switches/sec","\Thread($prefix*)\ID Process","\Thread($prefix*)\ID Thread")
$samples=@(Get-Counter -Counter $paths -SampleInterval 1 -MaxSamples $Seconds -ErrorAction SilentlyContinue)
$clock.Stop()
$rows=[Collections.Generic.List[object]]::new()
$totals=[Collections.Generic.List[double]]::new()
$missed=0;$matchedThreadSamples=0;$invalidThreadSamples=0
foreach($sample in $samples){
    $sum=0.;$found=0
    foreach($instance in ($sample.CounterSamples | Group-Object InstanceName)){
        $pid1=@($instance.Group|Where-Object Path -like '*\id process')
        $tid=@($instance.Group|Where-Object Path -like '*\id thread')
        $cs=@($instance.Group|Where-Object Path -like '*\context switches/sec')
        if($pid1.Count -ne 1 -or $tid.Count -ne 1 -or $cs.Count -ne 1){continue}
        if([int]$pid1[0].CookedValue -ne $ProcessId){continue};++$matchedThreadSamples;if($cs[0].Status -notin @(0,1)){++$invalidThreadSamples;continue}
        $rate=[double]$cs[0].CookedValue
        if([double]::IsNaN($rate) -or [double]::IsInfinity($rate) -or $rate -lt 0){++$invalidThreadSamples;continue}
        $rows.Add([pscustomobject]@{ThreadId=[int]$tid[0].CookedValue;SwitchesPerSecond=$rate})
        $sum+=$rate;++$found
    }
    if($found){$totals.Add($sum)}else{++$missed}
}
if(!$totals.Count){throw 'No PID-matched thread counter samples; do not report zero'}
$after=Get-Process -Id $ProcessId
if($after.StartTime -ne $start){throw 'PID was reused during the measurement'}
$threads=@($rows|Group-Object ThreadId|ForEach-Object {
    $m=$_.Group|Measure-Object SwitchesPerSecond -Average -Maximum
    [pscustomobject]@{ThreadId=[int]$_.Name;Mean=[math]::Round($m.Average,2);Peak=[math]::Round($m.Maximum,2);ObservedSamples=$_.Count}
}|Sort-Object Mean -Descending)
$total=$totals|Measure-Object -Average -Maximum
$report=[ordered]@{
    ProcessId=$ProcessId;Image=$prefix;RequestedSeconds=$Seconds;ElapsedSeconds=[math]::Round($clock.Elapsed.TotalSeconds,3)
    ValidSamples=$totals.Count;MissedSamples=$missed;MatchedThreadSamples=$matchedThreadSamples;InvalidThreadSamples=$invalidThreadSamples;CompleteCounterCoverage=($totals.Count -eq $Seconds -and $missed -eq 0 -and $invalidThreadSamples -eq 0);MeanContextSwitchesPerSecond=[math]::Round($total.Average,2)
    PeakContextSwitchesPerSecond=[math]::Round($total.Maximum,2)
    OneCoreCpuPercent=[math]::Round(($after.TotalProcessorTime.TotalMilliseconds-$begin)/($clock.Elapsed.TotalSeconds*10),3)
    PrivateCommitMiB=[math]::Round($after.PrivateMemorySize64/1MB,2);WorkingSetMiB=[math]::Round($after.WorkingSet64/1MB,2)
    Threads=$threads
}
$json=$report|ConvertTo-Json -Depth 5
if($OutputPath){[IO.File]::WriteAllText([IO.Path]::GetFullPath($OutputPath),$json)}
$json