# What a process spends, in cycles. Windows' own clock for it (TotalProcessorTime) looks once every 15.6 ms: what works
# in step with the screen is always caught by it, or never, and the same bar spends "0%" one day and "100%" the next.
Add-Type -Namespace Rmw -Name Cycles -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll")] static extern bool QueryProcessCycleTime(System.IntPtr process, out ulong cycles);
[System.Runtime.InteropServices.DllImport("kernel32.dll")] static extern bool QueryThreadCycleTime(System.IntPtr thread, out ulong cycles);
[System.Runtime.InteropServices.DllImport("kernel32.dll")] static extern System.IntPtr GetCurrentThread();
public static double Of(System.IntPtr process) { ulong cycles; return QueryProcessCycleTime(process, out cycles) ? (double)cycles : 0.0; }
public static double InOneMillisecond() {
    double most = 0.0;
    for (int i = 0; i < 5; ++i) { // (the best of a few: another program may take the processor in the middle of one)
        ulong before, after; QueryThreadCycleTime(GetCurrentThread(), out before);
        System.Diagnostics.Stopwatch time = System.Diagnostics.Stopwatch.StartNew(); while (time.ElapsedMilliseconds < 120) { }
        QueryThreadCycleTime(GetCurrentThread(), out after); most = System.Math.Max(most, (after - before) / time.Elapsed.TotalMilliseconds);
    }
    return most;
}
'@
$script:cyclesInOneMillisecond = [Rmw.Cycles]::InOneMillisecond()

# Of one processor, in per cent, while `Seconds` go by.
function Spent([System.Diagnostics.Process] $Process, [double] $Seconds) {
    $handle = $Process.Handle
    $before = [Rmw.Cycles]::Of($handle)
    $time = [System.Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Milliseconds ([int]($Seconds * 1000))
    ([Rmw.Cycles]::Of($handle) - $before) * 100.0 / $script:cyclesInOneMillisecond / $time.Elapsed.TotalMilliseconds
}
