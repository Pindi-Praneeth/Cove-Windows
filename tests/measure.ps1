# Run from the source root with this preview closed.
param([string]$Exe = (Join-Path $PWD 'release\Cove.exe'))
$ErrorActionPreference = 'Stop'
$target = (Resolve-Path -LiteralPath $Exe).Path
if (Get-Process -Name Cove -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $target }) { throw 'The preview is already running.' }
if (-not ('CoveProbe' -as [type])) {
    Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class CoveProbe {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string className, string title);
    [DllImport("user32.dll")]
    static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    public static bool Visible(int processId) {
        IntPtr hwnd = IntPtr.Zero;
        while ((hwnd = FindWindowEx(IntPtr.Zero, hwnd, "CoveDeskPill", null)) != IntPtr.Zero) {
            int id;
            if (GetWindowThreadProcessId(hwnd, out id) != 0 && id == processId && IsWindowVisible(hwnd)) return true;
        }
        return false;
    }
}
"@
}
$timer = [Diagnostics.Stopwatch]::StartNew()
$proc = Start-Process -WindowStyle Hidden -FilePath $Exe -ArgumentList '--verify-island' -PassThru
$first = $null
while (-not $proc.HasExited -and $timer.ElapsedMilliseconds -lt 5000) {
    if ([CoveProbe]::Visible($proc.Id)) { $first = $timer.ElapsedMilliseconds; break }
    Start-Sleep -Milliseconds 12
}
while (-not $proc.HasExited -and $timer.ElapsedMilliseconds -lt 6000) { Start-Sleep -Milliseconds 50 }
if ($proc.HasExited) { throw "Early exit $($proc.ExitCode)" }
$proc.Refresh()
$cpu = $proc.TotalProcessorTime.TotalMilliseconds
$start = $timer.ElapsedMilliseconds
$memory = @()
$visible = 0
while (-not $proc.HasExited -and $timer.ElapsedMilliseconds -lt 14500) {
    $proc.Refresh()
    $memory += $proc.WorkingSet64 / 1MB
    if ([CoveProbe]::Visible($proc.Id)) { $visible++ }
    Start-Sleep -Milliseconds 250
}
$proc.Refresh()
$duration = $timer.ElapsedMilliseconds - $start
$total = $proc.TotalProcessorTime.TotalMilliseconds - $cpu
if (!$proc.WaitForExit(15000)) { throw 'Verification timed out' }
[pscustomobject]@{
    ExitCode = $proc.ExitCode
    FirstVisibleWindowMs = $first
    SampleMs = $duration
    VisibleSamples = $visible
    Samples = $memory.Count
    CPUms = [Math]::Round($total, 1)
    SystemCpuPercent = [Math]::Round(100 * $total / $duration / [Environment]::ProcessorCount, 3)
    SingleCorePercent = [Math]::Round(100 * $total / $duration, 2)
    MeanWorkingSetMiB = [Math]::Round(($memory | Measure-Object -Average).Average, 2)
    MaxWorkingSetMiB = [Math]::Round(($memory | Measure-Object -Maximum).Maximum, 2)
}
