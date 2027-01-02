<#
    What Mira puts on the screen besides the bar: the widgets of the desktop, the pet, the island, and
    "Personalizar" (changing the bar on the bar). Run ONLY inside Windows Sandbox (run-in-sandbox.ps1 -Suite screen).

    A mouse does here what a person would: a widget is dragged, the pet is lifted, the bar's edge is pulled, a piece
    is taken off the bar. What was changed must be in the rice's file, and on the screen. Pictures go to the output
    folder for a look.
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
public static extern uint GetPixel(System.IntPtr dc, int x, int y);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern uint RegisterWindowMessageW(string name);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool PostMessageW(System.IntPtr window, uint message, System.IntPtr wParam, System.IntPtr lParam);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr WindowFromPoint(POINT at);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool GetCursorPos(out POINT at);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr GetShellWindow();
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr w);
[System.Runtime.InteropServices.DllImport("kernel32.dll")]
public static extern System.IntPtr OpenThread(uint access, bool inherit, uint thread);
[System.Runtime.InteropServices.DllImport("kernel32.dll")]
public static extern uint SuspendThread(System.IntPtr thread);
[System.Runtime.InteropServices.DllImport("kernel32.dll")]
public static extern uint ResumeThread(System.IntPtr thread);
[System.Runtime.InteropServices.DllImport("kernel32.dll")]
public static extern bool CloseHandle(System.IntPtr handle);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern short GetAsyncKeyState(int key);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern uint GetWindowThreadProcessId(System.IntPtr window, out uint process);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct GUITHREADINFO { public int Size; public uint Flags; public System.IntPtr Active; public System.IntPtr Focus; public System.IntPtr Capture; public System.IntPtr MenuOwner; public System.IntPtr MoveSize; public System.IntPtr Caret; public RECT CaretRect; }
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool GetGUIThreadInfo(uint thread, ref GUITHREADINFO info);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct POINT { public int X; public int Y; }
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern int GetClassNameW(System.IntPtr window, System.Text.StringBuilder text, int length);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct APPBARDATA { public int Size; public System.IntPtr Window; public uint Message; public uint Edge; public RECT Place; public System.IntPtr Extra; }
[System.Runtime.InteropServices.DllImport("shell32.dll")]
public static extern System.UIntPtr SHAppBarMessage(uint message, ref APPBARDATA data);
[System.Runtime.InteropServices.DllImport("gdi32.dll")]
public static extern bool BitBlt(System.IntPtr target, int x, int y, int width, int height, System.IntPtr source, int sourceX, int sourceY, uint operation);
'@

function Invoke-Rmw([string[]] $Arguments) {
    $output = & $rmw @Arguments --data-dir $data 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
. (Join-Path $PSScriptRoot 'cpu.ps1') # Spent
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
# Windows' taskbar hides by itself (our bar asks for it, so that it leaves the screen).
function Native-Hides {
    $data = New-Object Rmw.Win+APPBARDATA
    $data.Size = [System.Runtime.InteropServices.Marshal]::SizeOf($data)
    ([Rmw.Win]::SHAppBarMessage(4, [ref]$data).ToUInt64() -band 1) -eq 1 # ABM_GETSTATE, ABS_AUTOHIDE
}
function Arrow { (Get-ItemProperty 'HKCU:\Control Panel\Cursors' -ErrorAction SilentlyContinue).Arrow }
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

# Every window of ours of that class that shows: its rectangle.
function Ours([string] $Class) {
    $found = @()
    $window = [IntPtr]::Zero
    while (($window = [Rmw.Win]::FindWindowExW([IntPtr]::Zero, $window, "RicingManagerWindows.$Class", [NullString]::Value)) -ne [IntPtr]::Zero) {
        if ([Rmw.Win]::IsWindowVisible($window)) {
            $rect = New-Object Rmw.Win+RECT
            [void][Rmw.Win]::GetWindowRect($window, [ref]$rect)
            $found += [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
        }
    }
    $found
}
function Class-At([int] $X, [int] $Y) {
    $at = New-Object Rmw.Win+POINT
    $at.X = $X; $at.Y = $Y
    $text = New-Object System.Text.StringBuilder 128
    [void][Rmw.Win]::GetClassNameW([Rmw.Win]::WindowFromPoint($at), $text, 128)
    $text.ToString()
}
function Color-At([int] $X, [int] $Y) {
    $dc = [Rmw.Win]::GetDC([IntPtr]::Zero)
    $color = [Rmw.Win]::GetPixel($dc, $X, $Y)
    [void][Rmw.Win]::ReleaseDC([IntPtr]::Zero, $dc)
    '{0:X2}{1:X2}{2:X2}' -f ($color -band 0xFF), (($color -shr 8) -band 0xFF), (($color -shr 16) -band 0xFF)
}
function Class-Of([IntPtr] $Window) {
    if ($Window -eq [IntPtr]::Zero) { return '-' }
    $text = New-Object System.Text.StringBuilder 128
    [void][Rmw.Win]::GetClassNameW($Window, $text, 128)
    $text.ToString() -replace 'RicingManagerWindows\.', ''
}
# Who has the mouse: what is under it, what holds it, what is in front (for a check that says a press did nothing).
function Mouse-State {
    $at = New-Object Rmw.Win+POINT
    [void][Rmw.Win]::GetCursorPos([ref]$at)
    $bar = [Rmw.Win]::FindWindowW('RicingManagerWindows.BarEvents', [NullString]::Value)
    $process = [uint32]0
    $thread = [Rmw.Win]::GetWindowThreadProcessId($bar, [ref]$process)
    $info = New-Object Rmw.Win+GUITHREADINFO
    $info.Size = [System.Runtime.InteropServices.Marshal]::SizeOf($info)
    $known = [Rmw.Win]::GetGUIThreadInfo($thread, [ref]$info)
    "at $($at.X),$($at.Y) over $(Class-Of ([Rmw.Win]::WindowFromPoint($at))); front $(Class-Of ([Rmw.Win]::GetForegroundWindow())); ours: capture $(Class-Of $info.Capture) focus $(Class-Of $info.Focus) flags $($info.Flags) known $known; left button $([Rmw.Win]::GetAsyncKeyState(1))"
}
function Move-To([int] $X, [int] $Y) { [void][Rmw.Win]::SetCursorPos($X, $Y); Start-Sleep -Milliseconds 40 }
function Down { [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
function Up { [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
function Right-Click([int] $X, [int] $Y) {
    Move-To $X $Y
    Start-Sleep -Milliseconds 120
    [Rmw.Win]::mouse_event(0x0008, 0, 0, 0, [UIntPtr]::Zero)
    [Rmw.Win]::mouse_event(0x0010, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 700
}
# As a hand drags: down, a few steps, up.
function Drag([int] $FromX, [int] $FromY, [int] $ToX, [int] $ToY, [switch] $Hold) {
    Move-To $FromX $FromY
    Start-Sleep -Milliseconds 120
    Down
    foreach ($step in 1..12) {
        Move-To ([int]($FromX + ($ToX - $FromX) * $step / 12)) ([int]($FromY + ($ToY - $FromY) * $step / 12))
    }
    Start-Sleep -Milliseconds 150
    if (-not $Hold) { Up }
}
function Rice-Text { Get-Content (Join-Path $rice 'rice.toml') -Raw }
function Bar-Log { Get-Content (Join-Path $data 'logs\bar.log') -Raw -ErrorAction SilentlyContinue }

$screen = Screen-Bounds
Note 'screen' "$($screen.Width)x$($screen.Height)"
(New-Object -ComObject Shell.Application).MinimizeAll()
Start-Sleep -Seconds 1

# ---- 1. a whole look: a dock, four widgets, a cat, an island, drawn pointers -------------------------------------
$hidBefore = Native-Hides
$arrowBefore = Arrow
$rice = Join-Path $Work 'rice-screen'
New-Item -ItemType Directory -Force $rice | Out-Null
@'
schema = 1

[meta]
name = "Screen test"

[palette]
night = "#101020"
ink   = "#F0F0FF"
teal  = "#2CD5C4"

[appearance]
accent = "#2CD5C4"

[cursors]
style   = "soft"
fill    = "palette.teal"
outline = "palette.night"

[[bar]]
style      = "dock"
background = { kind = "solid", tint = "palette.night", opacity = 1.0 }
foreground = "palette.ink"
center     = ["start", "dock", "separator", "volume", "clock"]

[[widget]]
kind   = "clock"
anchor = "top-right"
x      = 40
y      = 40
size   = "medium"
style  = "solid"
tint   = "palette.night"

[[widget]]
kind   = "tasks"
anchor = "top-right"
x      = 40
y      = 220
size   = "medium"
tint   = "palette.night"

[[widget]]
kind   = "eyes"
anchor = "top-right"
x      = 40
y      = 400
size   = "small"

[[widget]]
kind   = "moon"
anchor = "top-right"
x      = 212
y      = 400
size   = "small"

[pet]
kind = "cat"
coat = "black"

[island]
tint       = "palette.night"
foreground = "palette.ink"
'@ | Out-File (Join-Path $rice 'rice.toml') -Encoding ascii
$r = Invoke-Rmw @('apply', $rice, '--wait')
Check 'screen:apply' ($r.code -eq 0) $r.output
Check 'screen:bar-running' (Wait-Until { $null -ne (Bar-Process) -and @(Bar-Rects).Count -eq 1 } 20) ''
$widgets = Wait-Until { @(Ours 'Widget').Count -eq 4 } 15
Check 'screen:widgets' $widgets "$(@(Ours 'Widget').Count) of 4: $((Ours 'Widget') -join ' ')"
Check 'screen:pet' (Wait-Until { @(Ours 'Pet').Count -eq 1 } 10) "$((Ours 'Pet') -join ' ')"
Check 'screen:island' (Wait-Until { @(Ours 'Island').Count -eq 1 } 10) "$((Ours 'Island') -join ' ')"
Start-Sleep -Seconds 4
Shot 'screen-1-look'

# The pointers are ours, drawn for this rice.
$arrow = (Get-ItemProperty 'HKCU:\Control Panel\Cursors' -ErrorAction SilentlyContinue).Arrow
$busy = (Get-ItemProperty 'HKCU:\Control Panel\Cursors' -ErrorAction SilentlyContinue).Wait
Check 'screen:pointers-drawn' ($arrow -like '*.cur' -and $busy -like '*.ani' -and (Test-Path ([Environment]::ExpandEnvironmentVariables($arrow)))) "arrow=$arrow wait=$busy"

# ---- 2. idle: nothing is made again, and little is spent ----------------------------------------------------------
$bar = Bar-Process
if ($bar) {
    $made = ([regex]::Matches((Bar-Log), 'bar window\(s\) shown')).Count
    $cpu = Spent $bar 12
    $bar.Refresh()
    Check 'screen:idle-is-not-rebuilt' (([regex]::Matches((Bar-Log), 'bar window\(s\) shown')).Count -eq $made) ''
    Check 'screen:idle-cpu' ($cpu -lt 6.0) ('{0:N2}% of a processor: a cat, four widgets, two pairs of eyes' -f $cpu)
    Note 'memory' ('{0:N1} MB private' -f ($bar.PrivateMemorySize64 / 1MB))
}

# ---- 3. a widget is under the windows, and goes where it is dragged ------------------------------------------------
$first = @(Ours 'Widget' | Sort-Object Top | Select-Object -First 1)[0]
$centerX = $first.Left + [int]($first.Width / 2)
$centerY = $first.Top + [int]($first.Height / 2)
$seen = Class-At $centerX $centerY
Check 'screen:widget-over-the-desktop' ($seen -eq 'RicingManagerWindows.Widget') "at its middle: $seen"
$test = Start-Process (Join-Path $Bin 'rmw_tiler_test_app.exe') 'OVER' -PassThru
[void](Wait-Until { [Rmw.Win]::FindWindowW('RmwTilerTestWindow', 'OVER') -ne [IntPtr]::Zero } 10)
[void][Rmw.Win]::ShowWindow([Rmw.Win]::FindWindowW('RmwTilerTestWindow', 'OVER'), 3)
Start-Sleep -Milliseconds 1200
$seen = Class-At $centerX $centerY
Check 'screen:widget-under-a-window' ($seen -eq 'RmwTilerTestWindow') "at its middle: $seen"
Shot 'screen-2-window-over'
# Show the desktop (Win+D) brings the desktop itself over every window: they are on it all the same. Then back under.
# (Explorer does not always do it at the first asking, and leaves that mode by itself when a window of its own comes:
# what it shows is read away from the widgets, and only then is it looked at where they are.)
function Desktop-Is-Shown { (Class-At 420 700) -ne 'RmwTilerTestWindow' }
function Show-Desktop([bool] $Want) {
    foreach ($i in 1..4) {
        if ((Desktop-Is-Shown) -eq $Want) { return $true }
        (New-Object -ComObject Shell.Application).ToggleDesktop()
        [void](Wait-Until { (Desktop-Is-Shown) -eq $Want } 3)
    }
    if (-not $Want) { [void][Rmw.Win]::ShowWindow([Rmw.Win]::FindWindowW('RmwTilerTestWindow', 'OVER'), 3) } # a window that comes ends it too
    Wait-Until { (Desktop-Is-Shown) -eq $Want } 3
}
$shown = Show-Desktop $true
[void](Wait-Until { (Class-At $centerX $centerY) -eq 'RicingManagerWindows.Widget' } 3)
$seen = Class-At $centerX $centerY
Check 'screen:widgets-stay-with-win-d' ($shown -and @(Ours 'Widget').Count -eq 4 -and $seen -eq 'RicingManagerWindows.Widget') "the desktop shows: $shown; $(@(Ours 'Widget').Count) of 4, at its middle: $seen"
Shot 'screen-2-win-d'
$ended = Show-Desktop $false
$under = Wait-Until { (Class-At $centerX $centerY) -eq 'RmwTilerTestWindow' } 4
Shot 'screen-2-win-d-again'
Check 'screen:widgets-under-again' $under "the windows are back: $ended; at its middle: $(Class-At $centerX $centerY)"
# With the desktop in front already, it comes over the windows and no window comes forward.
[void][Rmw.Win]::SetForegroundWindow([Rmw.Win]::GetShellWindow())
Start-Sleep -Milliseconds 3500
$shown = Show-Desktop $true
[void](Wait-Until { (Class-At $centerX $centerY) -eq 'RicingManagerWindows.Widget' } 3)
$seen = Class-At $centerX $centerY
# (Windows does not always show it when it is asked for from there: then there is nothing to look at.)
if ($shown) { Check 'screen:widgets-stay-with-the-desktop-in-front' ($seen -eq 'RicingManagerWindows.Widget') "the desktop shows: $shown; at its middle: $seen" }
else { Note 'desktop-in-front' 'Windows did not show the desktop from there' }
[void](Show-Desktop $false)
Stop-Process -Id $test.Id -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 800
$textBefore = Rice-Text
Drag $centerX $centerY ($centerX - 420) ($centerY + 260)
Start-Sleep -Milliseconds 500
$there = @(Ours 'Widget' | Where-Object { [Math]::Abs(($_.Left + $_.Width / 2) - ($centerX - 420)) -lt 24 -and [Math]::Abs(($_.Top + $_.Height / 2) - ($centerY + 260)) -lt 24 })
Check 'screen:widget-dragged' ($there.Count -eq 1) "wanted around $($centerX - 420),$($centerY + 260): $((Ours 'Widget') -join ' ')"
$written = Wait-Until { (Rice-Text) -ne $textBefore } 6
Check 'screen:widget-place-written' $written ''
Start-Sleep -Seconds 3
$still = @(Ours 'Widget' | Where-Object { [Math]::Abs(($_.Left + $_.Width / 2) - ($centerX - 420)) -lt 24 })
Check 'screen:widget-stays-there' ($still.Count -eq 1) "$((Ours 'Widget') -join ' ')"
Shot 'screen-3-widget-dragged'

# Moved again before the last place was written, read by the core and told back: it stays in the hand's last place,
# and never goes back to one before (v3.2.0 did, for more than a second).
$at = @(($centerX - 420), ($centerY + 260))
$wentBack = New-Object System.Collections.Generic.List[string]
foreach ($hop in 1..7) {
    $to = @(($centerX - 420 - 110 * ($hop % 2)), ($centerY + 260 - 60 * ($hop % 3)))
    # A quick hand: the next change comes about a second after the one before.
    [void][Rmw.Win]::SetCursorPos($at[0], $at[1]); Start-Sleep -Milliseconds 60
    [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40
    foreach ($step in 1..6) { [void][Rmw.Win]::SetCursorPos([int]($at[0] + ($to[0] - $at[0]) * $step / 6), [int]($at[1] + ($to[1] - $at[1]) * $step / 6)); Start-Sleep -Milliseconds 16 }
    [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
    $at = $to
    Start-Sleep -Milliseconds 120
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $for = if ($hop -eq 7) { 5000 } else { 500 + 90 * $hop }
    while ($clock.ElapsedMilliseconds -lt $for) {
        $here = @(Ours 'Widget' | Where-Object { [Math]::Abs(($_.Left + $_.Width / 2) - $at[0]) -lt 30 -and [Math]::Abs(($_.Top + $_.Height / 2) - $at[1]) -lt 30 })
        if ($here.Count -ne 1) { $wentBack.Add("move $hop after $($clock.ElapsedMilliseconds) ms: $((Ours 'Widget') -join ' ')") }
        Start-Sleep -Milliseconds 25
    }
}
Check 'screen:quick-moves-never-go-back' ($wentBack.Count -eq 0) "$($wentBack.Count) looks; $($wentBack | Select-Object -First 2)"

# Its menu, and taking one off: the last row.
$moon = @(Ours 'Widget' | Sort-Object Left | Select-Object -Last 1)[0]
Right-Click ($moon.Left + [int]($moon.Width / 2)) ($moon.Top + [int]($moon.Height / 2))
$menu = @(Ours 'Start')
Check 'screen:widget-menu' ($menu.Count -ge 1) "$($menu -join ' ')"
Shot 'screen-4-widget-menu'
if ($menu.Count -ge 1) {
    $panel = $menu[0]
    Click ($panel.Left + [int]($panel.Width / 2)) ($panel.Bottom - 44)
    Check 'screen:widget-removed' (Wait-Until { @(Ours 'Widget').Count -eq 3 } 4) "$(@(Ours 'Widget').Count) left"
    Check 'screen:widget-removal-written' (Wait-Until { ([regex]::Matches((Rice-Text), '\[\[widget\]\]')).Count -eq 3 } 6) ''
}

# The bar's menu, asked for on the clock: the clock's own tip stays away (it covered the last row, the one that goes
# back to Windows' taskbar).
$dock = @(Bar-Rects)[0]
$onClock = @(($dock.Right - 40), ($dock.Top + [int]($dock.Height / 2)))
Move-To ($onClock[0] - 6) $onClock[1]
Right-Click $onClock[0] $onClock[1]
Start-Sleep -Milliseconds 900
$menus = @(Ours 'Start').Count
$tips = @(Ours 'Tip').Count
Check 'screen:no-tip-over-the-menu' ($menus -eq 1 -and $tips -eq 0) "menus=$menus tips=$tips"
Shot 'screen-4-bar-menu'
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
[void](Wait-Until { @(Ours 'Start').Count -eq 0 } 3)
Move-To ($screen.Left + 300) ($screen.Top + 500)

# Explorer's desktop stops answering for a moment (its thread held here): the bar hears the mouse all the same. (The
# widgets belonged to the desktop, and shared its queue: the bar was deaf until Explorer came back.)
$process = [uint32]0
$shell = [Rmw.Win]::OpenThread(2, $false, [Rmw.Win]::GetWindowThreadProcessId([Rmw.Win]::GetShellWindow(), [ref]$process)) # THREAD_SUSPEND_RESUME
[void][Rmw.Win]::SuspendThread($shell)
try {
    # Over the desktop first, which cannot take it in now: what comes after it waited behind.
    foreach ($step in 0..6) { Move-To ($screen.Left + 500 + 40 * $step) ($screen.Top + 560 + 10 * $step) }
    Start-Sleep -Milliseconds 300
    Right-Click $onClock[0] $onClock[1]
    $hears = Wait-Until { @(Ours 'Start').Count -eq 1 } 4
}
finally {
    [void][Rmw.Win]::ResumeThread($shell)
    [void][Rmw.Win]::CloseHandle($shell)
}
Check 'screen:hears-the-mouse-with-explorer-busy' $hears "held: $shell; $(Mouse-State)"
Start-Sleep -Milliseconds 900
[System.Windows.Forms.SendKeys]::SendWait('{ESC}')
[void](Wait-Until { @(Ours 'Start').Count -eq 0 } 3)
Move-To ($screen.Left + 300) ($screen.Top + 500)

# ---- 4. the pet ----------------------------------------------------------------------------------------------------
$dock = @(Bar-Rects)[0]
# (It may have been up on the menu that just closed: it has a moment to come down.)
[void](Wait-Until { $at = @(Ours 'Pet')[0]; $at -and [Math]::Abs($at.Bottom - $dock.Top) -le 3 } 5)
$cat = @(Ours 'Pet')[0]
# (A step lifts it a little, more so since it is larger.)
Check 'screen:pet-on-the-bar' ($null -ne $cat -and [Math]::Abs($cat.Bottom - $dock.Top) -le 6 -and $cat.Left -ge $dock.Left - 60 -and $cat.Right -le $dock.Right + 60) "pet=$cat dock=$dock"
if ($cat) {
    $x = $cat.Left + [int]($cat.Width / 2)
    $y = $cat.Bottom - 14
    Drag $x $y ($x) ($y - 300) -Hold
    $held = @(Ours 'Pet')[0]
    Check 'screen:pet-lifted' ($held.Bottom -lt $dock.Top - 200) "pet=$held"
    Shot 'screen-5-pet-lifted'
    Up
    Check 'screen:pet-falls-back' (Wait-Until { [Math]::Abs(@(Ours 'Pet')[0].Bottom - $dock.Top) -le 3 } 5) "pet=$((Ours 'Pet') -join ' ')"
}

# ---- 5. the island --------------------------------------------------------------------------------------------------
$middle = $screen.Left + [int]($screen.Width / 2)
Move-To ($middle) ($screen.Bottom - 400)
Start-Sleep -Milliseconds 900
$closed = Color-At ($middle - 180) ($screen.Top + 120)
Move-To $middle ($screen.Top + 18)
Start-Sleep -Milliseconds 60
Move-To ($middle + 2) ($screen.Top + 19)
Start-Sleep -Milliseconds 1300
$opened = Color-At ($middle - 226) ($screen.Top + 120)
# Near black there, with the light of the wallpaper (or of what plays) in it.
$parts = 0, 2, 4 | ForEach-Object { [Convert]::ToInt32($opened.Substring($_, 2), 16) }
Check 'screen:island-opens' ($opened -ne $closed -and ($parts | Measure-Object -Maximum).Maximum -le 0x50) "before=$closed after=$opened"
Shot 'screen-6-island'
# Its tabs, one by one, for a look.
$tab = 0
foreach ($dx in -97, -56, -26, 24) {
    $tab++
    Click ($middle + $dx) ($screen.Top + 37)
    Shot "screen-6-island-$tab"
}
Move-To $middle ($screen.Bottom - 400)
Start-Sleep -Milliseconds 1500
$again = Color-At ($middle - 226) ($screen.Top + 120)
Check 'screen:island-closes' ($again -ne '101020') "after=$again"

# ---- 6. "Personalizar": the bar changed on the bar ------------------------------------------------------------------
$events = [Rmw.Win]::FindWindowW('RicingManagerWindows.BarEvents', [NullString]::Value)
[void][Rmw.Win]::PostMessageW($events, [Rmw.Win]::RegisterWindowMessageW('RicingManagerWindows.Customize'), [IntPtr]0, [IntPtr]0)
$opens = Wait-Until { @(Ours 'Start' | Where-Object { $_.Width -gt 700 }).Count -eq 1 } 8
Check 'screen:customize-opens' $opens "$((Ours 'Start') -join ' ')"
Start-Sleep -Milliseconds 900
Shot 'screen-7-customize'
if ($opens) {
    # It opened over the pet, which climbs on top of it (its feet stuck out below the panel). A window's shadow is part
    # of it: the panel starts a little lower.
    $climbs = Wait-Until {
        $panel = @(Ours 'Start' | Where-Object { $_.Width -gt 700 })[0]
        $pet = @(Ours 'Pet')[0]
        $panel -and $pet -and ($pet.Right -lt $panel.Left -or $pet.Left -gt $panel.Right -or ($pet.Bottom -ge $panel.Top -and $pet.Bottom -le $panel.Top + 60))
    } 4
    Check 'screen:pet-climbs-on-the-panel' $climbs "pet=$((Ours 'Pet') -join ' ') panel=$((Ours 'Start') -join ' ')"
    # Its inner edge pulled up: thicker.
    $dock = @(Bar-Rects)[0]
    $before = $dock.Height
    $state = Mouse-State
    Move-To ($dock.Left + [int]($dock.Width / 2)) ($dock.Top + 2)
    $there = Mouse-State
    Drag ($dock.Left + [int]($dock.Width / 2)) ($dock.Top + 2) ($dock.Left + [int]($dock.Width / 2)) ($dock.Top - 14) -Hold
    $held = Mouse-State
    Up
    $thicker = Wait-Until { @(Bar-Rects)[0].Height -ge $before + 12 } 4
    Check 'screen:edge-pulled' $thicker "from $before to $(@(Bar-Rects)[0].Height); before: $state; there: $there; held: $held; after: $(Mouse-State)"
    Check 'screen:thickness-written' (Wait-Until { (Rice-Text) -match '(?m)^thickness = 7\d' } 6) ''
    Start-Sleep -Milliseconds 1200
    Shot 'screen-8-thicker'
    # The clock, at the end of the dock, taken out of it.
    $dock = @(Bar-Rects)[0]
    Drag ($dock.Right - 60) ($dock.Top + [int]($dock.Height / 2)) ($dock.Right - 60) ($dock.Top - 420)
    $off = Wait-Until { $line = [regex]::Match((Rice-Text), '(?m)^center\s*=.*$').Value; $line -and $line -notmatch 'clock' } 6
    Check 'screen:piece-taken-off' $off ([regex]::Match((Rice-Text), '(?m)^center\s*=.*$').Value)
    Start-Sleep -Milliseconds 1200
    Shot 'screen-9-without-clock'
    # The bar carried to the top of the screen.
    $dock = @(Bar-Rects)[0]
    Drag ($dock.Left + 5) ($dock.Bottom - 6) ($middle) ($screen.Top + 40)
    Check 'screen:bar-carried-to-the-top' (Wait-Until { @(Bar-Rects)[0].Top -lt $screen.Top + 80 } 5) "$((Bar-Rects) -join ' ')"
    Start-Sleep -Milliseconds 1200
    Shot 'screen-10-top'
    # A click away from it ends it.
    Click ($screen.Left + 300) ($screen.Bottom - 200)
    Check 'screen:customize-closes' (Wait-Until { @(Ours 'Start' | Where-Object { $_.Width -gt 700 }).Count -eq 0 } 4) ''
}
Start-Sleep -Seconds 3
Check 'screen:what-changed-stays' (@(Bar-Rects)[0].Top -lt $screen.Top + 80 -and @(Ours 'Widget').Count -eq 3) "bar=$((Bar-Rects) -join ' ') widgets=$(@(Ours 'Widget').Count)"

# ---- 7. each part by itself, off and on -----------------------------------------------------------------------------
$islandUnderBar = @(Ours 'Island')[0]
$r = Invoke-Rmw @('part', 'bar', 'off', '--wait')
$gone = Wait-Until { @(Bar-Rects).Count -eq 0 -and (Native-Visible) } 12
Check 'part:bar-off' ($r.code -eq 0 -and $gone) "$($r.output) bars=$((Bar-Rects) -join ' ') windows-taskbar=$(Native-Visible)"
Check 'part:windows-taskbar-as-before' (Wait-Until { (Native-Hides) -eq $hidBefore } 8) "hides=$(Native-Hides), before the look $hidBefore"
Check 'part:the-rest-stays' (@(Ours 'Widget').Count -eq 3 -and @(Ours 'Pet').Count -eq 1 -and @(Ours 'Island').Count -eq 1) "widgets=$(@(Ours 'Widget').Count) pet=$(@(Ours 'Pet').Count) island=$(@(Ours 'Island').Count)"
# The bar was at the top: the island and the widgets go up to where it had been (Windows gives that room back a moment
# after the bar is gone; the island hung in the air).
$up = Wait-Until { $now = @(Ours 'Island')[0]; $now -and $islandUnderBar -and $now.Top -le $islandUnderBar.Top - 60 } 5
Check 'part:the-island-goes-up' $up "from $islandUnderBar to $(@(Ours 'Island')[0])"
Check 'part:listed-off' ((Invoke-Rmw @('part')).output -match '(?m)^bar\s+off') ''
Shot 'screen-11-without-the-bar'
$r = Invoke-Rmw @('apply', $rice, '--wait')
Start-Sleep -Seconds 4
Check 'part:another-look-leaves-it-off' ($r.code -eq 0 -and @(Bar-Rects).Count -eq 0 -and @(Ours 'Widget').Count -eq 3) "$($r.output) bars=$((Bar-Rects) -join ' ')"
foreach ($part in 'widgets', 'pet', 'island') { Invoke-Rmw @('part', $part, 'off', '--wait') | Out-Null }
$none = Wait-Until { @(Ours 'Widget').Count -eq 0 -and @(Ours 'Pet').Count -eq 0 -and @(Ours 'Island').Count -eq 0 } 10
Check 'part:screen-is-windows-again' ($none -and (Native-Visible)) "widgets=$(@(Ours 'Widget').Count) pet=$(@(Ours 'Pet').Count) island=$(@(Ours 'Island').Count)"
Check 'part:nothing-runs-for-nothing' (Wait-Until { $null -eq (Bar-Process) } 10) ''
$r = Invoke-Rmw @('part', 'cursors', 'off', '--wait')
Check 'part:cursors-off' ($r.code -eq 0 -and (Arrow) -eq $arrowBefore) "$($r.output) arrow=$(Arrow), before the look $arrowBefore"
$r = Invoke-Rmw @('part', 'cursors', 'on', '--wait')
$drawn = Arrow
Check 'part:cursors-on' ($r.code -eq 0 -and $drawn -like '*.cur' -and $drawn -ne $arrowBefore) "$($r.output) arrow=$drawn"
# Another pointer, alone: what the settings do as one is chosen.
(Rice-Text).Replace('style = "soft"', 'style = "neon"').Replace('style   = "soft"', 'style   = "neon"') | Out-File (Join-Path $rice 'rice.toml') -Encoding ascii
$r = Invoke-Rmw @('apply', $rice, '--only', 'cursors', '--wait')
Check 'part:another-pointer-at-once' ($r.code -eq 0 -and (Arrow) -ne $drawn -and @(Bar-Rects).Count -eq 0) "$($r.output) arrow=$(Arrow)"
foreach ($part in 'bar', 'widgets', 'pet', 'island') { Invoke-Rmw @('part', $part, 'on', '--wait') | Out-Null }
$all = Wait-Until { @(Bar-Rects).Count -eq 1 -and @(Ours 'Widget').Count -eq 3 -and @(Ours 'Pet').Count -eq 1 -and @(Ours 'Island').Count -eq 1 } 20
Check 'part:all-on-again' $all "bars=$(@(Bar-Rects).Count) widgets=$(@(Ours 'Widget').Count) pet=$(@(Ours 'Pet').Count) island=$(@(Ours 'Island').Count)"
Check 'part:windows-taskbar-hides-again' (Wait-Until { Native-Hides } 8) ''
Shot 'screen-12-all-on'

# The glass is of the wallpaper that is there now: a look with a white one (it kept the first one's, and was gray).
function Light-Widgets {
    @(Ours 'Widget' | Where-Object {
            $color = Color-At ($_.Left + [int]($_.Width / 2)) ($_.Top + 14)
            @(0, 2, 4 | Where-Object { [Convert]::ToInt32($color.Substring($_, 2), 16) -lt 200 }).Count -eq 0
        }).Count
}
$readBefore = @([regex]::Matches((Bar-Log), 'glass: the wallpaper of')).Count
New-Item -ItemType Directory -Force (Join-Path $rice 'assets') | Out-Null
$white = New-Object System.Drawing.Bitmap 320, 180
$graphics = [System.Drawing.Graphics]::FromImage($white); $graphics.Clear([System.Drawing.Color]::White); $graphics.Dispose()
$white.Save((Join-Path $rice 'assets\white.png'), [System.Drawing.Imaging.ImageFormat]::Png); $white.Dispose()
Add-Content (Join-Path $rice 'rice.toml') "`n[wallpaper]`nmode = `"per-monitor`"`n`n[[wallpaper.monitor]]`nmatch = `"all`"`nkind = `"image`"`nsource = `"assets/white.png`"`nfit = `"fill`"`n"
$r = Invoke-Rmw @('apply', $rice, '--wait')
$light = Wait-Until { (Light-Widgets) -ge 1 } 8
$reads = @([regex]::Matches((Bar-Log), 'glass: the wallpaper of')).Count - $readBefore
Check 'screen:glass-follows-the-wallpaper' ($r.code -eq 0 -and $light) "$($r.output) light=$(Light-Widgets) read again=$reads"
Shot 'screen-13-white'

# ---- 7a. what a person writes in the widgets --------------------------------------------------------------------------
# (v3.2.0: the form did not open at all, in any of them, and no test had ever clicked on one.)
Add-Type -Namespace Rmw -Name Front -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr GetForegroundWindow();
'@
$own = Join-Path $data 'widgets.json'
function Own-Text { Get-Content $own -Raw -Encoding UTF8 -ErrorAction SilentlyContinue }
function Form-Open { @(Ours 'Start').Count -eq 1 -and (Class-Of ([Rmw.Front]::GetForegroundWindow())) -eq 'Start' }
$list = @(Ours 'Widget' | Where-Object { $_.Left -gt (Screen-Bounds).Width - 440 -and $_.Width -gt 300 })[0] # (the bar is at the top by now: lower than the rice says)
Check 'write:the-tasks-are-there' ($null -ne $list) "$((Ours 'Widget') -join ' ')"
if ($list) {
    # Its card stands 16 px inside of its window; the "+" is at the card's top right.
    $plus = @(($list.Right - 16 - 30), ($list.Top + 16 + 28))
    Click $plus[0] $plus[1]
    Check 'write:the-form-opens' (Wait-Until { Form-Open } 5) "ours: $((Ours 'Start') -join ' '); front: $(Class-Of ([Rmw.Front]::GetForegroundWindow()))"
    Shot 'screen-7a-form'
    [System.Windows.Forms.SendKeys]::SendWait('Comprar pao'); Start-Sleep -Milliseconds 300
    Shot 'screen-7a-written'
    [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
    Check 'write:a-task-is-kept' (Wait-Until { (Own-Text) -match 'Comprar pao' } 6) "$(Own-Text)"
    Check 'write:the-form-closes' (Wait-Until { -not (Form-Open) } 4) ''
    Start-Sleep -Milliseconds 600
    Shot 'screen-7a-task'
    # Done; then off the list, by the "x" at the end of its line.
    $line = @(($list.Left + 16 + 120), ($list.Top + 16 + 66))
    Click $line[0] $line[1]
    Check 'write:a-click-does-it' (Wait-Until { (Own-Text) -match '"done":\s*true' } 5) "$(Own-Text)"
    Move-To ($list.Right - 16 - 60) $line[1]; Start-Sleep -Milliseconds 400
    Click ($list.Right - 16 - 30) $line[1]
    Check 'write:the-x-takes-it-off' (Wait-Until { (Own-Text) -notmatch 'Comprar pao' } 5) "$(Own-Text)"
    # Stretched by its lower left corner: the other corner stays, the rice has its size, and two clicks on the edge
    # give it back the one it had.
    $sizeBefore = @($list.Width, $list.Height)
    Drag ($list.Left + 18 + 6) ($list.Bottom - 18 - 6) ($list.Left + 18 + 6 - 70) ($list.Bottom - 18 - 6 + 90)
    Start-Sleep -Milliseconds 700
    $now = @(Ours 'Widget' | Where-Object { [Math]::Abs($_.Right - $list.Right) -le 2 -and [Math]::Abs($_.Top - $list.Top) -le 2 })[0]
    Check 'stretch:by-its-corner' ($now -and $now.Width -gt $sizeBefore[0] + 50 -and $now.Height -gt $sizeBefore[1] + 70) "before $($sizeBefore -join 'x'); now $((Ours 'Widget') -join ' ')"
    Check 'stretch:is-written' (Wait-Until { (Rice-Text) -match 'width\s*=\s*\d+' -and (Rice-Text) -match 'height\s*=\s*\d+' } 6) ''
    Shot 'screen-7a-stretched'
    if ($now) {
        $edge = @(($now.Left + [int]($now.Width / 2)), ($now.Bottom - 18 - 4))
        Move-To $edge[0] $edge[1]; Down; Up; Down; Up
        Check 'stretch:twice-is-as-before' (Wait-Until { @(Ours 'Widget' | Where-Object { [Math]::Abs($_.Width - $sizeBefore[0]) -le 1 -and [Math]::Abs($_.Height - $sizeBefore[1]) -le 1 -and [Math]::Abs($_.Right - $list.Right) -le 2 }).Count -ge 1 } 4) "$((Ours 'Widget') -join ' ')"
        Check 'stretch:is-written-too' (Wait-Until { (Rice-Text) -notmatch 'width\s*=\s*\d+' } 6) ''
        $list = @(Ours 'Widget' | Where-Object { [Math]::Abs($_.Right - $list.Right) -le 2 -and $_.Width -gt 300 } | Sort-Object { [Math]::Abs($_.Top - $list.Top) })[0]
        $plus = @(($list.Right - 16 - 30), ($list.Top + 16 + 28))
    }
    # Esc: nothing is written.
    Click $plus[0] $plus[1]
    [void](Wait-Until { Form-Open } 5)
    [System.Windows.Forms.SendKeys]::SendWait('nada{ESC}')
    Check 'write:esc-leaves-it' ((Wait-Until { -not (Form-Open) } 4) -and (Own-Text) -notmatch 'nada') "$(Own-Text)"
}

# ---- 7b. the companion of the mouse: the person's, whatever the look ------------------------------------------------
$settingsFile = Join-Path $data 'config\settings.toml'
function Choose-Buddy([string] $Lines) {
    New-Item -ItemType Directory -Force (Split-Path $settingsFile) | Out-Null
    "schema = 1`n$(if ($Lines) { "`n[buddy]`n$Lines`n" })" | Out-File $settingsFile -Encoding ascii
    Invoke-Rmw @('settings', 'reload') | Out-Null
}
# It is the pointer: the tip of its raised paw is where a click falls.
function Buddy-Is-The-Pointer([int] $X, [int] $Y) {
    $it = @(Ours 'Buddy')[0]
    $zoom = if ($it) { $it.Width / 136.0 } else { 1 }
    # It stands at one side of the point of its own small arrow, or at the other: behind the hand that goes.
    $aside = if ($it) { [Math]::Abs([Math]::Abs($X - $it.Left - 68 * $zoom) - 33 * $zoom) } else { 99 }
    $it -and $aside -le 2 -and [Math]::Abs($it.Top + (104 - 46.6) * $zoom - $Y) -le 2
}
# Where Windows' arrow points, in its own picture: the corner of an arrow, the middle of our dot.
Add-Type -Namespace Rmw -Name Cursor -MemberDefinition @'
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct INFO { public int Icon; public int X; public int Y; public System.IntPtr Mask; public System.IntPtr Color; }
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern System.IntPtr LoadCursorW(System.IntPtr app, System.IntPtr name);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool GetIconInfo(System.IntPtr icon, out INFO info);
[System.Runtime.InteropServices.DllImport("gdi32.dll")] public static extern bool DeleteObject(System.IntPtr what);
public static int PointsAt() { INFO i; if (!GetIconInfo(LoadCursorW(System.IntPtr.Zero, (System.IntPtr)32512), out i)) return -1; DeleteObject(i.Mask); DeleteObject(i.Color); return i.X; }
'@
function Arrow-Is-Ours { [Rmw.Cursor]::PointsAt() -ge 15 }
# Beside the arrow it sits down a little to the right of it and below: the place its feet are on.
function Buddy-Beside([int] $X, [int] $Y) {
    $it = @(Ours 'Buddy')[0]
    $zoom = if ($it) { $it.Width / 136.0 } else { 1 }
    $it -and [Math]::Abs($it.Left + 68 * $zoom - ($X + 33 * $zoom)) -le 16 * $zoom -and [Math]::Abs($it.Top + 104 * $zoom - ($Y + 60 * $zoom)) -le 16 * $zoom
}
$middle = Screen-Bounds
$spot = @([int]($middle.Width * 0.45), [int]($middle.Height * 0.4))
Move-To $spot[0] $spot[1]
Check 'buddy:none-until-chosen' (@(Ours 'Buddy').Count -eq 0) ''
$planned = @([regex]::Matches((Bar-Log), 'bar window\(s\) shown')).Count
Choose-Buddy "kind = `"cat`"`ncoat = `"ginger`""
Check 'buddy:comes' (Wait-Until { @(Ours 'Buddy').Count -eq 1 } 10) "$((Ours 'Buddy') -join ' ')"
Check 'buddy:is-the-pointer' (Wait-Until { Buddy-Is-The-Pointer $spot[0] $spot[1] } 6) "pointer $($spot -join ','), it $((Ours 'Buddy') -join ' ')"
Check 'buddy:the-arrow-is-a-dot' (Wait-Until { Arrow-Is-Ours } 4) "it points at $([Rmw.Cursor]::PointsAt())"
$it = @(Ours 'Buddy')[0]
if ($it) {
    $body = @(($it.Left + [int]($it.Width / 2)), ($it.Top + [int]($it.Height * 0.68)))
    Check 'buddy:clicks-go-through-it' ((Class-At $body[0] $body[1]) -ne 'RicingManagerWindows.Buddy') "under its body: $(Class-At $body[0] $body[1])"
    $colors = @(-12, -6, 0, 6, 12 | ForEach-Object { Color-At ($body[0] + $_) $body[1] } | Where-Object { $_ -ne 'FFFFFF' })
    Check 'buddy:is-drawn' ($colors.Count -ge 2) "over the white wallpaper: $($colors -join ' ')"
}
Shot 'screen-14-buddy'
$spot = @([int]($middle.Width * 0.7), [int]($middle.Height * 0.6))
foreach ($step in 1..20) { [void][Rmw.Win]::SetCursorPos([int]($middle.Width * (0.45 + 0.0125 * $step)), [int]($middle.Height * (0.4 + 0.01 * $step))); Start-Sleep -Milliseconds 16 }
Shot 'screen-15-buddy-runs'
Check 'buddy:goes-where-the-hand-goes' (Wait-Until { Buddy-Is-The-Pointer $spot[0] $spot[1] } 6) "pointer $($spot -join ','), it $((Ours 'Buddy') -join ' ')"
Down; Shot 'screen-16-buddy-taps'; Up
[Rmw.Win]::mouse_event(0x0800, 0, 0, [uint32]120, [UIntPtr]::Zero); Start-Sleep -Milliseconds 200
Shot 'screen-17-buddy-rolls'
foreach ($kind in 'dog', 'rabbit', 'hamster') {
    Choose-Buddy "kind = `"$kind`"`nsize = `"large`"`nvolume = 0"
    $plan = Wait-Until { (Get-Content (Join-Path $data 'bar\bars.json') -Raw -ErrorAction SilentlyContinue) -match "`"kind`":\s*`"$kind`"" } 8
    Check "buddy:changes-to-a-$kind" ($plan -and (Wait-Until { $b = @(Ours 'Buddy'); $b.Count -eq 1 -and $b[0].Width -gt 180 } 6)) "$((Ours 'Buddy') -join ' ')"
    Start-Sleep -Milliseconds 1500
    Shot "screen-18-buddy-$kind"
}
Check 'buddy:the-bar-is-not-made-again-much' (@([regex]::Matches((Bar-Log), 'bar window\(s\) shown')).Count - $planned -le 5) ''
# In a game or a film it is not there; after it, it is.
$full = Start-Process (Join-Path $Bin 'rmw_tiler_test_app.exe') @('FULL', '--fullscreen-after', '300') -PassThru
Check 'buddy:hides-in-full-screen' (Wait-Until { @(Ours 'Buddy').Count -eq 0 } 8) "$((Ours 'Buddy') -join ' ')"
Check 'buddy:the-arrow-is-back-in-full-screen' (Wait-Until { -not (Arrow-Is-Ours) } 4) "it points at $([Rmw.Cursor]::PointsAt())"
Stop-Process -Id $full.Id -Force -ErrorAction SilentlyContinue
Check 'buddy:is-back-after-it' (Wait-Until { @(Ours 'Buddy').Count -eq 1 -and (Arrow-Is-Ours) } 8) "it points at $([Rmw.Cursor]::PointsAt())"
# The bar killed with the arrow in its hands: the core gives it back, and the next bar takes it again.
$badly = { @(Select-String -Path (Join-Path $data 'logs\core*.log') -Pattern "pointer: a bar that ended badly" -ErrorAction SilentlyContinue).Count }
$badlyBefore = & $badly
Bar-Process | Stop-Process -Force
Check 'buddy:the-core-gives-the-arrow-back' (Wait-Until { (& $badly) -gt $badlyBefore } 10) ''
Check 'buddy:comes-again' (Wait-Until { @(Ours 'Buddy').Count -eq 1 -and (Arrow-Is-Ours) } 20) ''
Start-Sleep -Seconds 3
# Or beside the arrow, which is then the person's.
Choose-Buddy "kind = `"cat`"`nplace = `"beside`""
Check 'buddy:sits-beside-the-arrow' (Wait-Until { -not (Arrow-Is-Ours) -and (Buddy-Beside $spot[0] $spot[1]) } 10) "pointer $($spot -join ','), it $((Ours 'Buddy') -join ' ')"
Choose-Buddy "kind = `"cat`""
[void](Wait-Until { Arrow-Is-Ours } 8)
# Left alone it falls asleep, and then does next to nothing.
Start-Sleep -Seconds 27
$bar = Bar-Process
if ($bar) {
    $cpu = Spent $bar 8
    $bar.Refresh()
    Check 'buddy:asleep-it-costs-little' ($cpu -lt 9.0) ('{0:N2}% of a processor, with the cat and the widgets' -f $cpu)
    Shot 'screen-19-buddy-asleep'
}
Choose-Buddy ''
Check 'buddy:leaves' (Wait-Until { @(Ours 'Buddy').Count -eq 0 -and -not (Arrow-Is-Ours) } 8) "it points at $([Rmw.Cursor]::PointsAt())"
Check 'buddy:the-look-stays' (@(Bar-Rects).Count -eq 1 -and @(Ours 'Widget').Count -ge 1 -and @(Ours 'Pet').Count -eq 1) ''
Choose-Buddy "kind = `"rabbit`""
[void](Wait-Until { @(Ours 'Buddy').Count -eq 1 } 8)

# ---- 8. nothing of ours complained; the whole of it goes ------------------------------------------------------------
$complaints = @((Bar-Log) -split "`n" | Where-Object { $_ -match '\[(error|critical)\]|ERROR' })
Check 'screen:no-errors-in-the-log' ($complaints.Count -eq 0) (($complaints | Select-Object -First 4) -join ' | ')
Invoke-Rmw @('export', (Join-Path $Work 'saved-look'), '--name', 'Saved') | Out-Null
$saved = Get-Content (Join-Path $Work 'saved-look\rice.toml') -Raw -ErrorAction SilentlyContinue
Check 'screen:saved-look-is-whole' ($saved -match '\[\[widget\]\]' -and $saved -match '\[pet\]' -and $saved -match '\[island\]' -and $saved -match '\[\[bar\]\]' -and $saved -match 'style\s*=\s*"neon"') ''
$r = Invoke-Rmw @('restore', '--original', '--wait')
Check 'screen:restore' ($r.code -eq 0) $r.output
Check 'screen:all-gone' (Wait-Until { $null -eq (Bar-Process) -and @(Ours 'Widget').Count -eq 0 -and @(Ours 'Pet').Count -eq 0 -and @(Ours 'Island').Count -eq 0 -and @(Ours 'Buddy').Count -eq 0 } 12) ''
Check 'screen:native-back' (Wait-Until { Native-Visible } 10) ''
Check 'screen:arrow-back' ((Arrow) -eq $arrowBefore) "arrow=$(Arrow), before $arrowBefore"
Shot 'screen-13-restored'
# Chosen with no look at all: it alone comes, and Windows stays as it is.
Choose-Buddy "kind = `"hamster`""
Check 'buddy:comes-with-no-look' (Wait-Until { @(Ours 'Buddy').Count -eq 1 } 12) "$((Ours 'Buddy') -join ' ')"
Start-Sleep -Seconds 2
Check 'buddy:windows-stays-as-it-is' ((Native-Visible) -and @(Bar-Rects).Count -eq 0 -and @(Ours 'Widget').Count -eq 0) ''
Shot 'screen-20-buddy-alone'
Choose-Buddy ''
Check 'buddy:nothing-runs-after-it' (Wait-Until { $null -eq (Bar-Process) } 12) ''

Invoke-Rmw @('shutdown') | Out-Null
Start-Sleep -Seconds 2
if (Test-Path (Join-Path $data 'logs')) {
    Remove-Item (Join-Path $Out 'screen-logs') -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'screen-logs') -Recurse -Force
}

$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'screen.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
