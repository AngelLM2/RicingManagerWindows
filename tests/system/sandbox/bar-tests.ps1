<#
    M3 system tests (the custom taskbar). Run ONLY inside Windows Sandbox (run-in-sandbox.ps1
    -Suite bar): they hide the real (sandboxed) taskbar and reserve screen space.

    Acceptance of M3 (docs/04): a bar of any size/position as the rice says; the native taskbar
    hidden, and restored in < 3 s if rmw-bar is killed; the emergency hotkey works; Explorer
    restarts; <= 30 MB and ~0% CPU idle. Screenshots go to the output folder for a visual check.
#>
param(
    [Parameter(Mandatory)] [string] $Bin,
    [Parameter(Mandatory)] [string] $Work,
    [Parameter(Mandatory)] [string] $Out
)

$ErrorActionPreference = 'Continue'
$results = New-Object System.Collections.Generic.List[object]
function Check([string] $Name, $Condition, [string] $Detail = '') {
    $results.Add([pscustomobject]@{ name = $Name; ok = [bool]$Condition; detail = $Detail })
}
function Note([string] $Name, [string] $Detail) {
    $results.Add([pscustomobject]@{ name = "info:$Name"; ok = $true; detail = $Detail })
}

$rmw = Join-Path $Bin 'rmw.exe'
$data = Join-Path $Work 'data'

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -Namespace Rmw -Name Win -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr FindWindowW(string cls, string title);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsWindowVisible(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern void keybd_event(byte vk, byte scan, uint flags, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetCursorPos(int x, int y);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern void mouse_event(uint flags, int dx, int dy, uint data, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr GetForegroundWindow();
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsIconic(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern int GetWindowTextW(System.IntPtr window, System.Text.StringBuilder text, int length);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool GetWindowRect(System.IntPtr window, ref RECT rect);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr GetDC(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern int ReleaseDC(System.IntPtr window, System.IntPtr dc);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SystemParametersInfoW(uint action, uint param, ref RECT value, uint winIni);
[System.Runtime.InteropServices.DllImport("user32.dll", EntryPoint = "SystemParametersInfoW")]
public static extern bool SystemParameterBool(uint action, uint param, ref bool value, uint winIni);
[System.Runtime.InteropServices.DllImport("user32.dll", EntryPoint = "SystemParametersInfoW")]
public static extern bool SystemParameterSet(uint action, uint param, System.IntPtr value, uint winIni);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr FindWindowExW(System.IntPtr parent, System.IntPtr after, string cls, string title);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool ShowWindow(System.IntPtr window, int command);
[System.Runtime.InteropServices.DllImport("dwmapi.dll")]
public static extern int DwmGetWindowAttribute(System.IntPtr window, int attribute, ref RECT value, int size);
[System.Runtime.InteropServices.DllImport("gdi32.dll")]
public static extern bool BitBlt(System.IntPtr target, int x, int y, int width, int height, System.IntPtr source, int sourceX, int sourceY, uint operation);
// Where the windows of a class have been for `ms`, looked at every millisecond or two: from PowerShell a slide of 180 ms
// is over before the third look on a slow machine.
static System.Collections.Generic.Dictionary<long, bool> places = new System.Collections.Generic.Dictionary<long, bool>();
public static void Forget() { places.Clear(); }
public static int Watch(string cls, int ms)
{
    var watch = System.Diagnostics.Stopwatch.StartNew();
    while (watch.ElapsedMilliseconds < ms)
    {
        for (System.IntPtr window = System.IntPtr.Zero; (window = FindWindowExW(System.IntPtr.Zero, window, cls, null)) != System.IntPtr.Zero;)
        {
            RECT rect = new RECT();
            if (IsWindowVisible(window) && GetWindowRect(window, ref rect) && rect.Right > rect.Left) { places[((long)rect.Left << 32) ^ (uint)rect.Top] = true; }
        }
        System.Threading.Thread.Sleep(1);
    }
    return places.Count;
}
'@

function Invoke-Rmw([string[]] $Arguments) {
    $output = & $rmw @Arguments --data-dir $data 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 100
    }
    return [bool](& $Condition)
}
# [NullString]::Value: PowerShell turns $null into "" for string parameters, and FindWindow would
# then look for windows titled "".
function Native-Visible { [Rmw.Win]::IsWindowVisible([Rmw.Win]::FindWindowW('Shell_TrayWnd', [NullString]::Value)) }
function Bar-Process { Get-Process rmw-bar -ErrorAction SilentlyContinue | Select-Object -First 1 }
# Asked every time: .NET's Screen.WorkingArea is cached until a message loop sees the change.
function Work-Area {
    $rect = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::SystemParametersInfoW(0x30, 0, [ref]$rect, 0) # SPI_GETWORKAREA
    [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
}
function Screen-Bounds { [System.Windows.Forms.Screen]::PrimaryScreen.Bounds }
function Shot([string] $Name) {
    $bounds = Screen-Bounds
    $bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    # SRCCOPY | CAPTUREBLT: layered windows (our bar) are only in the capture with CAPTUREBLT,
    # which .NET's CopyFromScreen refuses as an enum value.
    $target = $graphics.GetHdc()
    $screenDc = [Rmw.Win]::GetDC([IntPtr]::Zero)
    [void][Rmw.Win]::BitBlt($target, 0, 0, $bounds.Width, $bounds.Height, $screenDc, $bounds.X, $bounds.Y, 0x40CC0020)
    [void][Rmw.Win]::ReleaseDC([IntPtr]::Zero, $screenDc)
    $graphics.ReleaseHdc($target)
    $bitmap.Save((Join-Path $Out "$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose(); $bitmap.Dispose()
}
function Click([int] $X, [int] $Y) {
    [void][Rmw.Win]::SetCursorPos($X, $Y)
    Start-Sleep -Milliseconds 150
    [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero) # left down
    [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero) # left up
    Start-Sleep -Milliseconds 700
}
function Title([IntPtr] $Window) {
    $text = New-Object System.Text.StringBuilder 256
    [void][Rmw.Win]::GetWindowTextW($Window, $text, 256)
    $text.ToString()
}
function Bar-Rect {
    $window = [Rmw.Win]::FindWindowW('RicingManagerWindows.Bar', [NullString]::Value)
    $rect = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::GetWindowRect($window, [ref]$rect)
    [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
}
# Every bar's rectangle (a rice may have several).
function Bar-Rects {
    $found = @()
    $window = [IntPtr]::Zero
    while (($window = [Rmw.Win]::FindWindowExW([IntPtr]::Zero, $window, 'RicingManagerWindows.Bar', [NullString]::Value)) -ne [IntPtr]::Zero) {
        if ([Rmw.Win]::IsWindowVisible($window)) {
            $rect = New-Object Rmw.Win+RECT
            [void][Rmw.Win]::GetWindowRect($window, [ref]$rect)
            $found += [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
        }
    }
    $found
}
# A maximized window, as the user sees it (its frame without DWM's invisible borders): under no bar.
function Maximized-Clear {
    $test = Start-Process (Join-Path $Bin 'rmw_tiler_test_app.exe') 'MAX' -PassThru
    [void](Wait-Until { [Rmw.Win]::FindWindowW('RmwTilerTestWindow', 'MAX') -ne [IntPtr]::Zero } 10)
    $window = [Rmw.Win]::FindWindowW('RmwTilerTestWindow', 'MAX')
    [void][Rmw.Win]::ShowWindow($window, 3) # SW_MAXIMIZE
    Start-Sleep -Milliseconds 1200
    $rect = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::DwmGetWindowAttribute($window, 9, [ref]$rect, 16) # DWMWA_EXTENDED_FRAME_BOUNDS
    $frame = [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
    $bars = @(Bar-Rects)
    $under = @($bars | Where-Object { $frame.IntersectsWith($_) })
    Stop-Process -Id $test.Id -Force -ErrorAction SilentlyContinue
    [pscustomobject]@{ clear = ($bars.Count -gt 0 -and $under.Count -eq 0); detail = "window=$frame bars=$($bars -join ' ') work=$(Work-Area)" }
}
function Write-Rice([string] $Folder, [string] $Bar) {
    New-Item -ItemType Directory -Force $Folder | Out-Null
    @"
schema = 1

[meta]
name = "Bar test"

[palette]
night = "#1a1b26"
ink = "#c0caf5"

$Bar
"@ | Out-File (Join-Path $Folder 'rice.toml') -Encoding ascii
}

# Something to look at behind the bar, and buttons for its window list: two Explorer windows.
Start-Process explorer.exe 'C:\Windows' | Out-Null
Start-Sleep -Seconds 2
Start-Process explorer.exe 'C:\Users' | Out-Null
Start-Sleep -Seconds 2

$screen = Screen-Bounds
$workBefore = Work-Area
Note 'screen' "$($screen.Width)x$($screen.Height) work=$($workBefore)"
Shot 'bar-0-before'

# ---- 1. a solid bottom bar replaces the native taskbar --------------------------------------------
$solid = Join-Path $Work 'rice-solid'
Write-Rice $solid @'
[start]
menu = "windows" # the bar by itself: ours is measured below

[[bar]]
position = "bottom"
thickness = 44
background = { kind = "solid", tint = "palette.night" }
foreground = "palette.ink"
hide_native_taskbar = true
left = ["start", "desktops", "windows"]
center = ["clock"]
right = ["media", "cpu", "memory", "network", "volume", "battery", "notifications", { id = "clock", format = "%d/%m/%Y" }]
'@
$r = Invoke-Rmw @('apply', $solid, '--wait')
Check 'bar:apply' ($r.code -eq 0) $r.output
$running = Wait-Until { $null -ne (Bar-Process) } 15
Check 'bar:running' $running ''
$hidden = Wait-Until { -not (Native-Visible) } 15
Check 'bar:native-hidden' $hidden ''
$reserved = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom - 44 } 10
Check 'bar:space-reserved' $reserved "work=$(Work-Area)"
Start-Sleep -Seconds 3
Shot 'bar-1-solid'

$bar = Bar-Process
if ($bar) {
    # Nothing changes: the bar stays the one it is (it followed its own space.json and rebuilt itself every 1.6 s).
    function Bars-Made { @(Get-Content (Join-Path $data 'logs\bar.log') -ErrorAction SilentlyContinue | Where-Object { $_ -match 'bar window\(s\) shown' }).Count }
    $made = Bars-Made
    $cpuBefore = $bar.TotalProcessorTime
    Start-Sleep -Seconds 10
    Check 'bar:idle-is-not-rebuilt' ((Bars-Made) -eq $made) "made $made times before, $(Bars-Made) after 10 s"
    $bar.Refresh()
    $cpu = ($bar.TotalProcessorTime - $cpuBefore).TotalMilliseconds / 10000.0 * 100.0
    $privateMb = $bar.PrivateMemorySize64 / 1MB
    Check 'bar:memory-under-30mb' ($privateMb -le 30) ('{0:N1} MB private' -f $privateMb)
    Check 'bar:cpu-idle' ($cpu -lt 1.0) ('{0:N2}% over 10 s (a clock ticks every second)' -f $cpu)
}
$status = (Invoke-Rmw @('status')).output
Check 'bar:status' ($status -match 'Bar: running') $status

# What plays: its cover and how far it is (a player of ours, without sound).
$cover = Join-Path $Work 'cover.png'
$bitmap = New-Object System.Drawing.Bitmap 300, 300
$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
$graphics.Clear([System.Drawing.Color]::Orange)
$bitmap.Save($cover, [System.Drawing.Imaging.ImageFormat]::Png)
$graphics.Dispose(); $bitmap.Dispose()
$player = Start-Process (Join-Path $Bin 'rmw_media_test_app.exe') -ArgumentList '"Chuva em Shibuya"', '"An artist"', "`"$cover`"", '200', '60' -PassThru
$mediaLog = Join-Path $data 'logs\bar.log'
$plays = Wait-Until { (Get-Content $mediaLog -Raw) -match 'media: w\d+ shows a track \(cover 96x96, 200 s long\)' } 15
# Asked of Windows too when the bar has none: a Windows without its media service (a server's) lists no player to
# anybody, and that says nothing of the bar.
$listed = -1
if (-not $plays) {
    try {
        Add-Type -AssemblyName System.Runtime.WindowsRuntime
        $type = [Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager, Windows.Media.Control, ContentType = WindowsRuntime]
        $asTask = @([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
                $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
        $task = $asTask.MakeGenericMethod($type).Invoke($null, @($type::RequestAsync()))
        if ($task.Wait(5000)) { $listed = @($task.Result.GetSessions()).Count }
    }
    catch { Note 'media-asked' "$_" }
}
$mediaSaid = "player running: $(-not $player.HasExited); Windows lists $listed; $((Get-Content $mediaLog | Where-Object { $_ -match 'media:' } | Select-Object -Last 3) -join ' | ')"
if (-not $plays -and $listed -eq 0) { Note 'media-cover-and-length' "not checked, this Windows lists no player: $mediaSaid" }
else { Check 'bar:media-cover-and-length' $plays $mediaSaid }
Start-Sleep -Seconds 1
Shot 'bar-1-media'
if (-not $player.HasExited) { Stop-Process -Id $player.Id -Force }

# The window list: its first button (after start and the desktop number) is the oldest window.
# Click: it comes to the front; again: it minimizes; again: it is back.
$buttonX = 8 + 34 + 5 + 38 + 5 + 17 # its icon: past Start and one desktop
$buttonY = $screen.Bottom - 22
# Each click is asked of Windows, which animates: wait for each state (up to 2 s).
Click $buttonX $buttonY
Start-Sleep -Milliseconds 500
$first = [Rmw.Win]::GetForegroundWindow()
$firstTitle = Title $first
Click $buttonX $buttonY
$minimized = Wait-Until { [Rmw.Win]::IsIconic($first) } 2
Click $buttonX $buttonY
$restored = Wait-Until { -not [Rmw.Win]::IsIconic($first) -and [Rmw.Win]::GetForegroundWindow() -eq $first } 2
Check 'bar:window-button-toggles' ($minimized -and $restored) "window='$firstTitle' minimized=$minimized restored=$restored"
Shot 'bar-1b-window-list'

# ---- 2. killing rmw-bar brings the native taskbar back in < 3 s, then the bar comes back -------
$bar = Bar-Process
$killedAt = Get-Date
Stop-Process -Id $bar.Id -Force
$back = Wait-Until { Native-Visible } 3
$elapsed = ((Get-Date) - $killedAt).TotalMilliseconds
Check 'bar:killed-native-back-under-3s' $back ('{0:N0} ms' -f $elapsed)
$restarted = Wait-Until { $null -ne (Bar-Process) -and -not (Native-Visible) } 15
Check 'bar:restarted-after-kill' $restarted ''

# ---- 3. the emergency hotkey always brings the native taskbar back -------------------------------
Start-Sleep -Seconds 2
foreach ($key in 0x11, 0x12, 0x5B) { [Rmw.Win]::keybd_event($key, 0, 0, [UIntPtr]::Zero) } # Ctrl Alt Win
[Rmw.Win]::keybd_event(0x54, 0, 0, [UIntPtr]::Zero); [Rmw.Win]::keybd_event(0x54, 0, 2, [UIntPtr]::Zero) # T
foreach ($key in 0x5B, 0x12, 0x11) { [Rmw.Win]::keybd_event($key, 0, 2, [UIntPtr]::Zero) }
$emergency = Wait-Until { (Native-Visible) -and $null -eq (Bar-Process) } 5
Check 'bar:emergency-hotkey' $emergency ''
Start-Sleep -Seconds 1
$status = (Invoke-Rmw @('status')).output
Check 'bar:emergency-status-off' ($status -match 'Bar: off') $status
$r = Invoke-Rmw @('action', 'bar.on', '--wait')
$on = Wait-Until { $null -ne (Bar-Process) -and -not (Native-Visible) } 15
Check 'bar:on-again' ($r.code -eq 0 -and $on) $r.output

# ---- 3b. saving the applied rice updates its bar, without an apply -------------------------------
$text = Get-Content (Join-Path $solid 'rice.toml') -Raw
$text.Replace('thickness = 44', 'thickness = 56') | Out-File (Join-Path $solid 'rice.toml') -Encoding ascii
$followed = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom - 56 } 10
Check 'bar:follows-rice-edits' $followed "work=$(Work-Area)"
Set-Content (Join-Path $solid 'rice.toml') 'this is not toml [' -Encoding ascii
Start-Sleep -Seconds 3
Check 'bar:broken-edit-keeps-bar' ((Work-Area).Bottom -eq $screen.Bottom - 56 -and $null -ne (Bar-Process)) "work=$(Work-Area)"

# ---- 3c. an auto-hidden bar takes no space and comes back with the mouse ------------------------
$autohide = Join-Path $Work 'rice-autohide'
Write-Rice $autohide @'
[[bar]]
position = "bottom"
thickness = 40
autohide = true
hide_native_taskbar = true
left = ["start", "windows"]
right = ["clock"]
'@
$r = Invoke-Rmw @('apply', $autohide, '--wait')
Check 'bar:autohide-apply' ($r.code -eq 0) $r.output
$free = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom } 10
[void][Rmw.Win]::SetCursorPos([int]($screen.Width / 2), [int]($screen.Height / 2))
$tucked = Wait-Until { (Bar-Rect).Top -ge $screen.Bottom - 2 } 8
Check 'bar:autohide-reserves-nothing-and-tucks' ($free -and $tucked) "work=$(Work-Area) bar=$(Bar-Rect)"
[void][Rmw.Win]::SetCursorPos([int]($screen.Width / 2), $screen.Bottom - 1)
$shown = Wait-Until { (Bar-Rect).Top -eq $screen.Bottom - 40 } 5
Shot 'bar-1c-autohide-shown'
[void][Rmw.Win]::SetCursorPos([int]($screen.Width / 2), [int]($screen.Height / 2))
$away = Wait-Until { (Bar-Rect).Top -ge $screen.Bottom - 2 } 5
Check 'bar:autohide-follows-the-mouse' ($shown -and $away) "shown=$shown tucked-again=$away"

# ---- 4. looks: floating, rounded, translucent; acrylic; a vertical bar ---------------------------
$float = Join-Path $Work 'rice-float'
Write-Rice $float @'
[[bar]]
position = "top"
mode = "float"
thickness = 40
length = "60%"
margin = [10, 0]
radius = 14
background = { kind = "transparent", tint = "palette.night", opacity = 0.75 }
foreground = "palette.ink"
hide_native_taskbar = true
left = ["start"]
center = ["clock"]
'@
$r = Invoke-Rmw @('apply', $float, '--wait')
Check 'bar:float-apply' ($r.code -eq 0) $r.output
$released = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom -and (Work-Area).Top -eq $screen.Top } 10
Check 'bar:float-reserves-nothing' $released "work=$(Work-Area)"
Start-Sleep -Seconds 3
Shot 'bar-2-float-rounded'

$acrylic = Join-Path $Work 'rice-acrylic'
Write-Rice $acrylic @'
[[bar]]
position = "bottom"
thickness = 48
background = { kind = "acrylic", tint = "palette.night", opacity = 0.35 }
foreground = "palette.ink"
hide_native_taskbar = true
left = ["start"]
right = ["clock"]

[[bar]]
position = "left"
thickness = 52
background = "solid"
left = ["start"]
right = [{ id = "clock", format = "%H" }]
'@
$r = Invoke-Rmw @('apply', $acrylic, '--wait')
Check 'bar:two-bars-apply' ($r.code -eq 0) $r.output
$both = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom - 48 -and (Work-Area).Left -eq 52 } 10
Check 'bar:two-bars-reserve' $both "work=$(Work-Area)"
Start-Sleep -Seconds 3
Shot 'bar-3-acrylic-and-left'

# ---- 4b. M10: the five styles; a dock as long as its apps; the bar slides in ----------------------
function Centered($Rect) { [Math]::Abs(($Rect.Left + $Rect.Right) - ($screen.Left + $screen.Right)) -le 4 }
$styled = Join-Path $Work 'rice-styled'
$styleChecks = [ordered]@{
    'windows' = { (Work-Area).Bottom -eq $screen.Bottom - 48 -and (Bar-Rect).Width -eq $screen.Width }
    'status'  = { (Work-Area).Top -eq $screen.Top + 30 -and (Bar-Rect).Height -eq 30 }
    'side'    = { (Work-Area).Left -eq $screen.Left + 52 -and (Bar-Rect).Width -eq 52 }
    # The island and the dock keep maximized windows clear of them too (v1.7), margins included.
    'island'  = { $b = Bar-Rect; (Work-Area).Top -eq $screen.Top + 46 -and $b.Top -eq $screen.Top + 8 -and $b.Width -lt $screen.Width -and (Centered $b) }
    'dock'    = { $b = Bar-Rect; (Work-Area).Bottom -eq $screen.Bottom - 70 -and $b.Bottom -eq $screen.Bottom - 10 -and $b.Width -lt $screen.Width / 2 -and (Centered $b) }
}
# The Sandbox turns Windows' animation effects off; on for this part (the bar slides when they are on).
[void][Rmw.Win]::SystemParameterSet(0x1043, 0, [IntPtr]1, 2) # SPI_SETCLIENTAREAANIMATION, send the change
$animations = $false
[void][Rmw.Win]::SystemParameterBool(0x1042, 0, [ref]$animations, 0) # SPI_GETCLIENTAREAANIMATION
Note 'animations' "Windows' animation effects: $animations"
foreach ($style in $styleChecks.Keys) {
    Write-Rice $styled "[[bar]]`nstyle = `"$style`"`n"
    # Applied in the background while the bar's place is watched: it slides in from its edge.
    $applying = Start-Process $rmw -ArgumentList @('apply', "`"$styled`"", '--wait', '--data-dir', "`"$data`"") -WindowStyle Hidden -PassThru
    [Rmw.Win]::Forget()
    $positions = 0
    $sampleUntil = (Get-Date).AddSeconds(8)
    while ((Get-Date) -lt $sampleUntil -and -not ($applying.HasExited -and $positions -gt 4)) {
        $positions = [Rmw.Win]::Watch('RicingManagerWindows.Bar', 150)
    }
    $applying.WaitForExit(30000) | Out-Null
    $r = [pscustomobject]@{ code = $applying.ExitCode; output = '' }
    $placed = Wait-Until $styleChecks[$style] 10
    Check "bar:style-$style" ($r.code -eq 0 -and $placed) "work=$(Work-Area) bar=$(Bar-Rect) apply=$($r.code): $($r.output)"
    $max = Maximized-Clear
    Check "bar:style-$style-maximized-clear" $max.clear $max.detail
    if ($style -eq 'island') {
        Check 'bar:slides-in' ((-not $animations) -or $positions -ge 4) "$positions positions while it came (animations: $animations)"
    }
    Start-Sleep -Seconds 2
    Shot "bar-4b-style-$style"
}
# A status bar on top and a dock below (Miku 39): a maximized window between them, under neither (v1.7).
Write-Rice $styled "[[bar]]`nstyle = `"status`"`n`n[[bar]]`nstyle = `"dock`"`n"
$r = Invoke-Rmw @('apply', $styled, '--wait')
[void](Wait-Until { @(Bar-Rects).Count -eq 2 } 10)
Start-Sleep -Seconds 2
$max = Maximized-Clear
Check 'bar:top-and-dock-maximized-clear' ($r.code -eq 0 -and $max.clear) "$($max.detail) apply=$($r.code)"
Shot 'bar-4b-top-and-dock'
# Icons only: a name that folds in as another app comes to the front would change the length too.
Write-Rice $styled "[start]`nmenu = `"windows`"`n`n[[bar]]`nstyle = `"dock`"`ncenter = [`"start`", { id = `"dock`", labels = false }, `"separator`", `"tray`", `"clock`"]`n"
[void](Invoke-Rmw @('apply', $styled, '--wait'))
Start-Sleep -Seconds 2

# The dock: as long as its apps; another app, a longer dock. v1.8: it grows over several frames (the owner:
# "as barras precisam ser mais fluidas quando vão expandir").
$before = (Bar-Rect).Width
$widths = New-Object System.Collections.Generic.List[int]
$console = Start-Process charmap.exe -PassThru # an app of its own: a console may join a Terminal already in the dock
$sampleUntil = (Get-Date).AddSeconds(12) # an app's first start may take a while
while ((Get-Date) -lt $sampleUntil) {
    $w = (Bar-Rect).Width
    if ($widths.Count -eq 0 -or $widths[$widths.Count - 1] -ne $w) {
        $widths.Add($w)
        if ($widths.Count -eq 2) { $sampleUntil = (Get-Date).AddSeconds(2) }
    }
    Start-Sleep -Milliseconds 4
}
$grew = Wait-Until { (Bar-Rect).Width -ge $before + 30 -and (Centered (Bar-Rect)) } 10
Check 'bar:dock-grows-with-its-apps' $grew "before=$before now=$((Bar-Rect).Width)"
$between = @($widths | Where-Object { $_ -gt $before -and $_ -lt (Bar-Rect).Width }).Count
Check 'v18:dock-grows-smoothly' ($between -ge 3) "widths seen: $($widths -join ' ')"
Shot 'bar-4b-dock-more-apps'
$bar = Bar-Process
if ($bar) {
    Start-Sleep -Seconds 2
    $bar.Refresh(); $cpuBefore = $bar.TotalProcessorTime
    Start-Sleep -Seconds 10
    $bar.Refresh()
    $cpu = ($bar.TotalProcessorTime - $cpuBefore).TotalMilliseconds / 10000.0 * 100.0
    $privateMb = $bar.PrivateMemorySize64 / 1MB
    Check 'bar:dock-memory-under-55mb' ($privateMb -le 55) ('{0:N1} MB private, after a bar with our Start' -f $privateMb)
    Check 'bar:dock-cpu-idle' ($cpu -lt 1.0) ('{0:N2}% over 10 s' -f $cpu)
}

# ---- 4b2. its icons, carried to either side of each other -----------------------------------------------------------
# The owner, on v3.2.0: an icon taken to the right came back, to the left it went; and the bar was made again each time.
function Dock-Faces([int] $Count) {
    # What is drawn in the middle of each icon, in a few colors: an icon is known by it wherever it stands.
    $b = Bar-Rect
    $picture = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $graphics = [System.Drawing.Graphics]::FromImage($picture)
    $target = $graphics.GetHdc(); $screenDc = [Rmw.Win]::GetDC([IntPtr]::Zero)
    [void][Rmw.Win]::BitBlt($target, 0, 0, $b.Width, $b.Height, $screenDc, $b.Left, $b.Top, 0x40CC0020)
    [void][Rmw.Win]::ReleaseDC([IntPtr]::Zero, $screenDc); $graphics.ReleaseHdc($target); $graphics.Dispose()
    $faces = @()
    foreach ($i in 0..($Count - 1)) {
        $x0 = [int]($b.Width / 2 + ($i - ($Count - 1) / 2) * $dockStep) - 11; $y0 = [int]($b.Height / 2) - 11
        $face = New-Object int[] 192; $k = 0
        foreach ($gy in 0..7) { foreach ($gx in 0..7) {
                $c = $picture.GetPixel([Math]::Max(0, [Math]::Min($b.Width - 1, $x0 + $gx * 3)), [Math]::Max(0, [Math]::Min($b.Height - 1, $y0 + $gy * 3)))
                $face[$k] = $c.R; $face[$k + 1] = $c.G; $face[$k + 2] = $c.B; $k += 3
            } }
        $faces += , $face
    }
    $picture.Dispose()
    , $faces
}
# The icons there are now, by the numbers they had in `$Known`.
function Dock-Order($Known) {
    $now = Dock-Faces $Known.Count
    $order = foreach ($face in $now) {
        $best = -1; $least = [int]::MaxValue
        foreach ($i in 0..($Known.Count - 1)) {
            $far = 0; for ($k = 0; $k -lt 192; $k += 2) { $far += [Math]::Abs($face[$k] - $Known[$i][$k]) }
            if ($far -lt $least) { $least = $far; $best = $i }
        }
        $best
    }
    $order -join ''
}
function Carry-Icon([int] $From, [int] $To, [int] $Count) {
    $b = Bar-Rect; $y = $b.Top + [int]($b.Height / 2)
    $at = { param($i) [int]($b.Left + $b.Width / 2 + ($i - ($Count - 1) / 2) * $dockStep) }
    $x0 = & $at $From; $x1 = & $at $To
    [void][Rmw.Win]::SetCursorPos($x0, $y); Start-Sleep -Milliseconds 120
    [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40
    foreach ($s in 1..10) { [void][Rmw.Win]::SetCursorPos([int]($x0 + ($x1 - $x0) * $s / 10), $y); Start-Sleep -Milliseconds 16 }
    if ($script:shootHeld) { Shot $script:shootHeld; $script:shootHeld = $null }
    [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 30
    [void][Rmw.Win]::SetCursorPos($screen.Left + 300, $screen.Top + 300)
}
$listed = @((Invoke-Rmw @('apps')).output -split "`r?`n" | Where-Object { $_ -match '\s->\s' })
$pins = @(foreach ($name in 'Control Panel', 'Task Manager', 'Windows PowerShell', 'Command Prompt', 'Run') {
        $one = $listed | Where-Object { $_ -match ('^' + [regex]::Escape($name) + '\s+->') } | Select-Object -First 1
        if ($one) { ($one -split '\s+->\s+')[1].Trim() -replace '\\', '\\' }
    }) | Select-Object -First 2
$written = ($pins | ForEach-Object { '"' + $_ + '"' }) -join ', '
Write-Rice $styled ("[start]`nmenu = `"windows`"`n`n[[bar]]`nstyle = `"dock`"`ncenter = [{ id = `"dock`", labels = false, pinned = [" + $written + "] }]`n")
$dockToml = Join-Path $styled 'rice.toml'
[void](Invoke-Rmw @('apply', $styled, '--wait'))
Start-Sleep -Seconds 3
$narrow = (Bar-Rect).Width
$second = Start-Process (Join-Path $Bin 'rmw_tiler_test_app.exe') 'ICONS' -PassThru
[void](Wait-Until { (Bar-Rect).Width -ge $narrow + 30 } 10)
Start-Sleep -Milliseconds 1500
$dockStep = (Bar-Rect).Width - $narrow
$count = [int][Math]::Round(((Bar-Rect).Width - 2) / $dockStep)
[void][Rmw.Win]::SetCursorPos($screen.Left + 300, $screen.Top + 300); Start-Sleep -Milliseconds 700
$known = Dock-Faces $count
$start = -join (0..($count - 1))
Check 'dock:icons-are-told-apart' ($pins.Count -eq 2 -and $count -ge 4 -and (Dock-Order $known) -eq $start) "pins: $($pins -join ' '); $count icons, step $dockStep, order $(Dock-Order $known)"
$dockWindow = [Rmw.Win]::FindWindowW('RicingManagerWindows.Bar', [NullString]::Value); $dockProcess = (Bar-Process).Id
$last = $count - 1
function Moved([string] $Order, [int] $From, [int] $To) { $l = New-Object System.Collections.Generic.List[char] (, $Order.ToCharArray()); $c = $l[$From]; $l.RemoveAt($From); $l.Insert($To, $c); -join $l }
$order = $start; $script:shootHeld = 'bar-4b2-icon-in-the-hand'
# (from, to): a pinned one to the far right, an open one to the far left and back, one place each way, and back.
foreach ($step in @(0, $last, 'pinned-to-the-right'), @(($last - 1), 0, 'open-to-the-left'), @(0, ($last - 1), 'open-to-the-right'), @(1, 2, 'one-place-right'), @(2, 1, 'one-place-left'), @($last, 0, 'pinned-back-to-the-left')) {
    $order = Moved $order $step[0] $step[1]
    Carry-Icon $step[0] $step[1] $count
    $seen = New-Object System.Collections.Generic.List[string]
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Milliseconds 250
    while ($clock.ElapsedMilliseconds -lt 3200) { $seen.Add((Dock-Order $known)); Start-Sleep -Milliseconds 60 }
    $wrong = @($seen | Where-Object { $_ -ne $order })
    Check "dock:$($step[2])" ($wrong.Count -eq 0) "wanted $order; saw $(($seen | Select-Object -Unique) -join ' ')"
    if ($step[2] -eq 'pinned-to-the-right') {
        Shot 'bar-4b2-icon-at-the-right'
        $line = (Get-Content $dockToml | Select-String 'pinned').Line
        Check 'dock:the-place-is-written' ($line -match '"\*"') "$line"
    }
}
Check 'dock:the-same-bar-all-along' ([Rmw.Win]::FindWindowW('RicingManagerWindows.Bar', [NullString]::Value) -eq $dockWindow -and (Bar-Process).Id -eq $dockProcess) ''
if ($second) { Stop-Process -Id $second.Id -Force -ErrorAction SilentlyContinue }
if ($console) { Stop-Process -Id $console.Id -Force -ErrorAction SilentlyContinue }

# ---- 4b3. what the network, the volume and the clock open: our panels, unless Windows' are wanted -------------------
function Panel-Width {
    $window = [IntPtr]::Zero
    while (($window = [Rmw.Win]::FindWindowExW([IntPtr]::Zero, $window, 'RicingManagerWindows.Start', [NullString]::Value)) -ne [IntPtr]::Zero) {
        $rect = New-Object Rmw.Win+RECT
        if ([Rmw.Win]::IsWindowVisible($window) -and [Rmw.Win]::GetWindowRect($window, [ref]$rect) -and $rect.Right -gt $rect.Left) { return $rect.Right - $rect.Left }
    }
    0
}
$panels = Join-Path $Work 'rice-panels'
Write-Rice $panels "[start]`nmenu = `"windows`"`n`n[[bar]]`nposition = `"bottom`"`nthickness = 48`nhide_native_taskbar = true`nleft = [`"network`"]`ncenter = [`"volume`"]`nright = [`"clock`"]`n"
[void](Invoke-Rmw @('apply', $panels, '--wait'))
[void](Wait-Until { (Bar-Rect).Height -eq 48 } 10)
Start-Sleep -Seconds 2
$line = $screen.Bottom - 24
$middle = [int](($screen.Left + $screen.Right) / 2)
Click ($screen.Left + 26) $line
$network = Panel-Width
Shot 'bar-4b-panel-network'
Click $middle $line
$sound = Panel-Width
Shot 'bar-4b-panel-sound'
Check 'panels:network-and-volume-open-ours' ($network -gt 350 -and $sound -eq $network) "network=$network volume=$sound"
Click $middle $line
Check 'panels:the-same-click-closes' (Wait-Until { (Panel-Width) -eq 0 } 3) ''
Click ($screen.Right - 40) $line
$calendar = Panel-Width
Shot 'bar-4b-panel-calendar'
Check 'panels:clock-opens-the-month' ($calendar -gt 300 -and $calendar -lt $network) "calendar=$calendar"
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
Check 'panels:escape-closes' (Wait-Until { (Panel-Width) -eq 0 } 3) ''
$panelSettings = Join-Path $data 'config\settings.toml'
New-Item -ItemType Directory -Force (Split-Path $panelSettings) | Out-Null
$settingsBefore = if (Test-Path $panelSettings) { [IO.File]::ReadAllText($panelSettings) } else { $null }
"schema = 1`n`n[core]`nkeep_in_tray = true`n`n[panels]`nours = false`n" | Out-File $panelSettings -Encoding ascii
$heardPanels = Wait-Until { (Get-Content (Join-Path $data 'bar\bars.json') -Raw -ErrorAction SilentlyContinue) -match '"panels":\s*\{\s*"ours":\s*false' } 15
Start-Sleep -Seconds 3
Click $middle $line
Check 'panels:windows-own-when-wanted' ($heardPanels -and (Panel-Width) -eq 0) "plan heard: $heardPanels"
Click $middle $line # the sound is back as it was
if ($null -ne $settingsBefore) { [IO.File]::WriteAllText($panelSettings, $settingsBefore) } else { "schema = 1`n`n[core]`nkeep_in_tray = true`n" | Out-File $panelSettings -Encoding ascii }
[void](Wait-Until { (Get-Content (Join-Path $data 'bar\bars.json') -Raw -ErrorAction SilentlyContinue) -match '"panels":\s*\{\s*"ours":\s*true' } 15)
Start-Sleep -Seconds 3

# ---- 4c. M11: Ricing Manager's Start ---------------------------------------------------------------
function Start-Visible { (Panel-Width) -gt 0 } # every panel is a window of that class: the one that shows
function Press-Start {
    $b = Bar-Rect
    [void][Rmw.Win]::SetCursorPos($b.Left + 26, $b.Top + [int]($b.Height / 2))
    Start-Sleep -Milliseconds 150
    $watch = [Diagnostics.Stopwatch]::StartNew()
    [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
    [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
    while (-not (Start-Visible) -and $watch.ElapsedMilliseconds -lt 3000) { Start-Sleep -Milliseconds 2 }
    return $watch.ElapsedMilliseconds
}
$apps = @((Invoke-Rmw @('apps')).output -split "`r?`n" | Where-Object { $_ -match '\s->\s' })
$pickedApp = $null
foreach ($name in 'Windows PowerShell', 'Command Prompt', 'Notepad', 'Paint', 'Calculator') {
    $pickedApp = $apps | Where-Object { $_ -match ('^' + [regex]::Escape($name) + '\s+->') } | Select-Object -First 1
    if ($pickedApp) { break }
}
$appName = ($pickedApp -split '\s+->\s+')[0].Trim()
$appId = ($pickedApp -split '\s+->\s+')[1].Trim()
Note 'start-app' "$appName = $appId"
$startRice = Join-Path $Work 'rice-start'
Write-Rice $startRice ("[start]`nmenu = `"ours`"`npinned = [`"" + ($appId -replace '\\', '\\') + "`"]`n`n[[bar]]`nstyle = `"status`"`n")
$r = Invoke-Rmw @('apply', $startRice, '--wait')
$placed = Wait-Until { (Work-Area).Top -eq $screen.Top + 30 -and (Bar-Rect).Height -eq 30 } 20
Check 'start:apply' ($r.code -eq 0 -and $placed) "$($r.output) work=$(Work-Area) bar=$(Bar-Rect) native=$(Native-Visible)"
Start-Sleep -Seconds 2

$openMs = Press-Start
$opened = Start-Visible
Check 'start:opens-from-the-button' $opened ''
Check 'start:opens-under-150ms' ($opened -and $openMs -lt 150) ('{0} ms' -f $openMs)
Start-Sleep -Milliseconds 400
Shot 'bar-4c-start-open'
$before = @(Get-Process | ForEach-Object Id)
# The whole name: it is the first match (a few letters could match another app first).
[System.Windows.Forms.SendKeys]::SendWait(($appName -replace '([+^%~(){}\[\]])', '{$1}'))
Start-Sleep -Milliseconds 600
Shot 'bar-4c-start-search'
[System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
$new = $null
$launched = Wait-Until {
    $script:new = @(Get-Process | Where-Object { $before -notcontains $_.Id -and $_.Name -notmatch '^(rmw|conhost|svchost|RuntimeBroker|dllhost|backgroundTaskHost|smartscreen|SearchHost|StartMenuExperienceHost)' })
    # Windows starts processes of its own now and then (taskhostw): the app itself is waited for.
    @($script:new | Where-Object { $_.Name -match 'powershell|cmd|notepad|mspaint|calc' }).Count -gt 0
} 15
$opensWhat = @($script:new | Where-Object { $_.Name -match 'powershell|cmd|notepad|mspaint|calc' })
Check 'start:search-and-enter-opens-the-app' ($launched -and $opensWhat.Count -gt 0) "$appName -> $(($script:new | ForEach-Object Name) -join ', ')"
Check 'start:closes-after-it-opened-one' (-not (Start-Visible)) ''
$script:new | Stop-Process -Force -ErrorAction SilentlyContinue

$againMs = Press-Start
Note 'start-open-again' ('{0} ms' -f $againMs)
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
Check 'start:escape-closes' ((Wait-Until { -not (Start-Visible) } 3)) ''

# The Win key, when the user wants it (settings.toml [start] win_key).
$settingsFile = Join-Path $data 'config\settings.toml'
New-Item -ItemType Directory -Force (Split-Path $settingsFile) | Out-Null
"schema = 1`n`n[core]`nkeep_in_tray = true`n`n[start]`nwin_key = true`n" | Out-File $settingsFile -Encoding ascii
$heard = Wait-Until { (Get-Content (Join-Path $data 'bar\bars.json') -Raw -ErrorAction SilentlyContinue) -match '"winKey":\s*true' } 15
Start-Sleep -Seconds 3
[Rmw.Win]::keybd_event(0x5B, 0, 0, [UIntPtr]::Zero) # Win down
[Rmw.Win]::keybd_event(0x5B, 0, 2, [UIntPtr]::Zero) # Win up
$byKey = Wait-Until { Start-Visible } 3
Check 'start:win-key-opens-ours' ($heard -and $byKey) "plan heard: $heard"
Shot 'bar-4c-start-win-key'
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
[void](Wait-Until { -not (Start-Visible) } 3)
# Win+E: Windows' own shortcut, untouched.
[Rmw.Win]::keybd_event(0x5B, 0, 0, [UIntPtr]::Zero)
[Rmw.Win]::keybd_event(0x45, 0, 0, [UIntPtr]::Zero)
[Rmw.Win]::keybd_event(0x45, 0, 2, [UIntPtr]::Zero)
[Rmw.Win]::keybd_event(0x5B, 0, 2, [UIntPtr]::Zero)
Start-Sleep -Seconds 1
Check 'start:win-shortcuts-stay-windows' (-not (Start-Visible)) ''
# Off: the Win key is Windows' (its own Start opens; Esc closes it).
"schema = 1`n`n[core]`nkeep_in_tray = true`n`n[start]`nwin_key = false`n" | Out-File $settingsFile -Encoding ascii
[void](Wait-Until { (Get-Content (Join-Path $data 'bar\bars.json') -Raw -ErrorAction SilentlyContinue) -match '"winKey":\s*false' } 15)
Start-Sleep -Seconds 3
[Rmw.Win]::keybd_event(0x5B, 0, 0, [UIntPtr]::Zero)
[Rmw.Win]::keybd_event(0x5B, 0, 2, [UIntPtr]::Zero)
Start-Sleep -Seconds 1
Check 'start:win-key-is-windows-again' (-not (Start-Visible)) ''
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
Start-Sleep -Milliseconds 500

# ---- 4d. v1.8: Start with hundreds of apps (the owner's PC: 239, and "Todos os apps" restarted the bar) --
$stressFolder = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\RmwStress'
New-Item -ItemType Directory -Force $stressFolder | Out-Null
# 400 programs of their own: shortcuts to one program are one app for Windows (the first try listed none).
$stressApps = Join-Path $Work 'stress-apps'
New-Item -ItemType Directory -Force $stressApps | Out-Null
$shell = New-Object -ComObject WScript.Shell
foreach ($i in 0..399) {
    $exe = Join-Path $stressApps ('RmwStressApp{0:D3}.exe' -f $i)
    Copy-Item (Join-Path $Bin 'rmw_tiler_test_app.exe') $exe -Force # a Win32 app: started by the bar itself
    $link = $shell.CreateShortcut((Join-Path $stressFolder ('RmwStress App {0:D3}.lnk' -f $i)))
    $link.TargetPath = $exe
    $link.Arguments = ('Stress{0:D3}' -f $i)
    $link.IconLocation = "$env:WINDIR\System32\shell32.dll,$($i % 300)"
    $link.Save()
}
# Windows lists new shortcuts once it has looked at the Start menu folder again (here, not even after three
# minutes): Explorer and Start's host start again, then the list (shell:AppsFolder, what the menu reads too).
Get-Process StartMenuExperienceHost -ErrorAction SilentlyContinue | Stop-Process -Force
Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
if (-not (Wait-Until { Get-Process explorer -ErrorAction SilentlyContinue } 20)) { Start-Process explorer.exe }
$listed = Wait-Until { (Invoke-Rmw @('apps')).output -match 'RmwStress App 399' } 120
Note 'stress-apps' "$(@(Get-ChildItem $stressFolder).Count) shortcuts; listed by Windows: $listed"
# A new bar plan makes the menu again, with the new list.
Write-Rice $startRice ("[start]`nmenu = `"ours`"`n`n[[bar]]`nstyle = `"status`"`nthickness = 30`n")
$r = Invoke-Rmw @('apply', $startRice, '--wait')
[void](Wait-Until { (Bar-Rect).Height -eq 30 } 20)
Start-Sleep -Seconds 8 # the list and the icons load on their own thread
$barBefore = Bar-Process
$barId = if ($barBefore) { $barBefore.Id } else { 0 }
$memoryBefore = if ($barBefore) { $barBefore.PrivateMemorySize64 / 1MB } else { 0 }
$coreLog = Join-Path $data 'logs\core.log'
$restartsBefore = @(Select-String -Path $coreLog -Pattern 'worker bar passed its memory limit' -ErrorAction SilentlyContinue).Count
[void](Press-Start)
Start-Sleep -Milliseconds 1600
$menu = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect([Rmw.Win]::FindWindowW('RicingManagerWindows.Start', [NullString]::Value), [ref]$menu)
$menuScale = 1.0
# With nothing pinned, the apps are there at once. A click beside things must not take the keyboard from the
# search (it did: nothing typed after that was searched, nor the next time it opened).
Click ([int](($menu.Left + $menu.Right) / 2)) ($menu.Bottom - 74)
Start-Sleep -Milliseconds 400
Shot 'bar-4d-start-all-apps'
# Down the whole list and back, while the icons come.
[void][Rmw.Win]::SetCursorPos($menu.Left + [int](300 * $menuScale), $menu.Top + [int](350 * $menuScale))
foreach ($notch in 1..60) { [Rmw.Win]::mouse_event(0x0800, 0, 0, [uint32]4294967176, [UIntPtr]::Zero); Start-Sleep -Milliseconds 30 } # -120
Shot 'bar-4d-start-all-apps-scrolled'
foreach ($notch in 1..60) { [Rmw.Win]::mouse_event(0x0800, 0, 0, 120, [UIntPtr]::Zero); Start-Sleep -Milliseconds 15 }
$bar = Bar-Process
$memoryOpen = if ($bar) { $bar.Refresh(); $bar.PrivateMemorySize64 / 1MB } else { 0 }
$restarts = @(Select-String -Path $coreLog -Pattern 'worker bar passed its memory limit' -ErrorAction SilentlyContinue).Count - $restartsBefore
Check 'v18:start-all-apps-keeps-the-bar' ($bar -and $bar.Id -eq $barId -and $restarts -eq 0 -and (Start-Visible)) "bar $barId -> $(if ($bar) { $bar.Id }); memory restarts: $restarts"
# What the open menu costs on top of the bar (icons at the size shown, only the rows in sight made).
Check 'v18:start-all-apps-memory' ($memoryOpen - $memoryBefore -lt 20 -and $memoryOpen -lt 90) ('{0:N1} MB before, {1:N1} MB with 400+ apps open' -f $memoryBefore, $memoryOpen)
Note 'start-log' ((Get-Content (Join-Path $data 'logs\bar.log') -Tail 30 | Where-Object { $_ -match 'start menu' }) -join ' | ')
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
[void](Wait-Until { -not (Start-Visible) } 3)
Start-Sleep -Milliseconds 400
# A search typed fast, then Enter: an app the bar starts lives on its own (not in the bar's job: it had the
# bar's memory ceiling and died with it).
[void](Press-Start)
Start-Sleep -Milliseconds 300
$typed = [Diagnostics.Stopwatch]::StartNew()
[System.Windows.Forms.SendKeys]::SendWait('RmwStress App 123')
$typingMs = $typed.ElapsedMilliseconds
Start-Sleep -Milliseconds 500
Shot 'bar-4d-start-search'
[System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
$charmap = $null
$started = Wait-Until { $script:charmap = Get-Process RmwStressApp123 -ErrorAction SilentlyContinue | Select-Object -First 1; $null -ne $script:charmap } 10
if ($listed) {
    Check 'v18:start-opens-from-the-search' $started "typing took $typingMs ms"
}
else {
    Note 'start-opens-from-the-search' "not checked: Windows did not list the test shortcuts (started: $started)"
}
$barNow = Bar-Process
if ($started -and $barNow) {
    Stop-Process -Id $barNow.Id -Force
    [void](Wait-Until { $b = Bar-Process; $null -ne $b -and $b.Id -ne $barNow.Id } 15)
    Start-Sleep -Seconds 2
    Check 'v18:app-outlives-the-bar' ($null -ne (Get-Process -Id $script:charmap.Id -ErrorAction SilentlyContinue)) "RmwStressApp123 $($script:charmap.Id)"
}
Get-Process RmwStressApp* -ErrorAction SilentlyContinue | Stop-Process -Force
Remove-Item $stressFolder -Recurse -Force -ErrorAction SilentlyContinue

# Back to the two reserving bars the next steps expect.
$r = Invoke-Rmw @('apply', $acrylic, '--wait')
[void](Wait-Until { (Work-Area).Bottom -eq $screen.Bottom - 48 } 10)

# ---- 5. Explorer restarts: the bars and the hidden taskbar survive -------------------------------
Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
if (-not (Wait-Until { Get-Process explorer -ErrorAction SilentlyContinue } 20)) { Start-Process explorer.exe }
Start-Sleep -Seconds 8
$survived = Wait-Until { $null -ne (Bar-Process) -and -not (Native-Visible) } 15
Check 'bar:explorer-restart' $survived "native=$(Native-Visible) work=$(Work-Area)"
$reservedAgain = Wait-Until { (Work-Area).Bottom -eq $screen.Bottom - 48 } 10
Check 'bar:explorer-restart-reserves' $reservedAgain "work=$(Work-Area)"
Shot 'bar-4-after-explorer-restart'

# ---- 6. restore: no bar, the native taskbar and its settings as before ---------------------------
$r = Invoke-Rmw @('restore', '--original', '--wait')
Check 'bar:restore' ($r.code -eq 0) $r.output
$gone = Wait-Until { $null -eq (Bar-Process) -and (Native-Visible) } 10
Check 'bar:restore-bar-gone-native-back' $gone ''
$workAfter = Wait-Until { "$(Work-Area)" -eq "$workBefore" } 10
Check 'bar:restore-work-area' $workAfter "before=$workBefore after=$(Work-Area)"
Shot 'bar-5-restored'

Invoke-Rmw @('shutdown') | Out-Null
Start-Sleep -Seconds 2
# Its own folder: another suite's logs go to theirs.
if (Test-Path (Join-Path $data 'logs')) {
    Remove-Item (Join-Path $Out 'bar-logs') -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'bar-logs') -Recurse -Force
}

$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'bar.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
