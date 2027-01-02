<#
    M7 system tests (rmw-settings). Run ONLY inside Windows Sandbox (run-in-sandbox.ps1 -Suite
    settings): it applies rices and changes the theme.

    Acceptance of M7 (docs/04): what M1-M6 do can be done from the window; it opens in < 600 ms
    (warm); closing it frees all it held (the process ends); Narrator can work the main pages (here:
    UI Automation, what Narrator reads, finds and presses the controls); 100%-200% scale.
    Every page is captured (settings-<page>.png) for a look.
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
trap {
    $results.Add([pscustomobject]@{ name = 'script:error'; ok = $false; detail = ($_.Exception.ToString() + ' at ' + $_.InvocationInfo.PositionMessage) })
    continue
}

$rmw = Join-Path $Bin 'rmw.exe'
$settingsExe = Join-Path $Bin 'rmw-settings.exe'
$data = Join-Path $Work 'data'

Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type -Namespace Rmw -Name Win -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool GetWindowRect(System.IntPtr window, out RECT rect);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetWindowPos(System.IntPtr window, System.IntPtr after, int x, int y, int cx, int cy, uint flags);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool ShowWindow(System.IntPtr window, int command);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsIconic(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetForegroundWindow(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern System.IntPtr GetForegroundWindow();
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetCursorPos(int x, int y);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern void keybd_event(byte vk, byte scan, uint flags, System.UIntPtr extra);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
'@
$UIA = [System.Windows.Automation.AutomationElement]
$Scope = [System.Windows.Automation.TreeScope]

function Invoke-Rmw([string[]] $Arguments) {
    $output = $null | & $rmw @Arguments --data-dir $data 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 50
    }
    return [bool](& $Condition)
}
function Settings-Processes { @(Get-Process rmw-settings -ErrorAction SilentlyContinue) }
function Start-Settings([hashtable] $Environment = @{}) {
    $info = New-Object System.Diagnostics.ProcessStartInfo $settingsExe
    $info.Arguments = "--data-dir `"$data`""
    $info.UseShellExecute = $false
    foreach ($key in $Environment.Keys) { $info.EnvironmentVariables[$key] = $Environment[$key] }
    $started = Get-Date
    $process = [System.Diagnostics.Process]::Start($info)
    $shown = Wait-Until { $process.Refresh(); $process.MainWindowHandle -ne [IntPtr]::Zero } 20
    $ms = ((Get-Date) - $started).TotalMilliseconds
    [pscustomobject]@{ process = $process; shown = $shown; ms = $ms }
}
function Window-Of($Process) {
    try {
        if ($Process.HasExited) { return $null }
        $Process.Refresh()
        $handle = [IntPtr]$Process.MainWindowHandle
        if ($handle -eq [IntPtr]::Zero) { return $null }
        return $UIA::FromHandle($handle)
    }
    catch {
        $results.Add([pscustomobject]@{ name = 'script:window-of'; ok = $false; detail = $_.Exception.ToString() })
        return $null
    }
}
function Screen-Shot([string] $Name) {
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($bounds.X, $bounds.Y, 0, 0, $bitmap.Size)
    $bitmap.Save((Join-Path $Out "settings-$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose(); $bitmap.Dispose()
}
function Find-Named($Window, [string] $Name) {
    if ($null -eq $Window) { return $null }
    $condition = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Name)
    $Window.FindFirst($Scope::Descendants, $condition)
}
# What can be pressed by that name: never a heading or a card with the same words.
function Find-Button($Window, [string] $Name) {
    if ($null -eq $Window) { return $null }
    $named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Name)
    $pressed = New-Object System.Windows.Automation.PropertyCondition($UIA::IsInvokePatternAvailableProperty, $true)
    $Window.FindFirst($Scope::Descendants, (New-Object System.Windows.Automation.AndCondition($named, $pressed)))
}
function Press($Window, [string] $Name) {
    $element = $null
    # Found, and enabled: buttons wait while an operation is still running (as a person would).
    [void](Wait-Until { $script:found = Find-Button $Window $Name; $null -ne $script:found -and $script:found.Current.IsEnabled } 10)
    $element = $script:found
    if (-not $element) { return $false }
    try {
        $pattern = $element.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
        $pattern.Invoke()
        Start-Sleep -Milliseconds 400
        return $true
    }
    catch { return $false }
}
# A tab of the navigation: only the tab, never a heading or a card with the same words.
function Press-Tab($Window, [string] $Name) {
    if ($null -eq $Window) { return $false }
    $tab = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, [System.Windows.Automation.ControlType]::TabItem)
    $named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Name)
    $isThatTab = New-Object System.Windows.Automation.AndCondition($tab, $named)
    if (-not (Wait-Until { $null -ne $Window.FindFirst($Scope::Descendants, $isThatTab) } 5)) { return $false }
    return (Take ($Window.FindFirst($Scope::Descendants, $isThatTab)))
}
# Presses or picks an element as Narrator would; with the mouse when it offers neither.
function Take($element) {
    if ($null -eq $element) { return $false }
    foreach ($pattern in [System.Windows.Automation.InvokePattern]::Pattern, [System.Windows.Automation.SelectionItemPattern]::Pattern) {
        $found = $null
        if ($element.TryGetCurrentPattern($pattern, [ref]$found)) {
            try {
                if ($found -is [System.Windows.Automation.InvokePattern]) { $found.Invoke() } else { $found.Select() }
                Start-Sleep -Milliseconds 400
                return $true
            }
            catch { }
        }
    }
    return (Click-Element $element)
}
# The way a person takes to a page (ADR-0027): the bar at the top, then the side menu of Visual and Settings.
function Go($Window, [string] $Page) {
    if ($Page -eq 'Rices') {
        if (-not (Press-Tab $Window 'Home')) { return $false }
        for ($i = 0; $i -lt 4 -and $null -eq (Find-Named $Window 'Manage rices'); $i++) { Scroll-Page $Window }
        return (Press $Window 'Manage rices')
    }
    if ('Colors', 'Wallpaper', 'Cursors', 'Sounds', 'Icons', 'Lock screen' -contains $Page) {
        if (-not (Press-Tab $Window 'Visual')) { return $false }
    }
    elseif ('Bar', 'Widgets', 'Pet and island' -contains $Page) {
        if (-not (Press-Tab $Window 'On the screen')) { return $false }
    }
    elseif ('General', 'Hotkeys and rules', 'Diagnostics', 'About' -contains $Page) {
        if (-not (Press $Window 'Settings')) { return $false }
    }
    return (Press-Tab $Window $Page)
}
# The wheel, over the middle of the window.
function Scroll-Page($Window) {
    $box = $Window.Current.BoundingRectangle
    [void][Rmw.Win]::SetCursorPos([int]($box.X + $box.Width / 2), [int]($box.Y + $box.Height * 0.7))
    Start-Sleep -Milliseconds 150
    foreach ($notch in 1..4) { [Rmw.Win]::mouse_event(0x0800, 0, 0, [uint32]4294967176, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
    Start-Sleep -Milliseconds 300
}
# Keys pressed together, and let go.
function Chord([byte[]] $Keys) {
    foreach ($key in $Keys) { [Rmw.Win]::keybd_event($key, 0, 0, [UIntPtr]::Zero) }
    [array]::Reverse($Keys)
    foreach ($key in $Keys) { [Rmw.Win]::keybd_event($key, 0, 2, [UIntPtr]::Zero) }
}
# One of a row of options (a radio button).
function Choose($Window, [string] $Option) {
    if ($null -eq $Window) { return $false }
    $radio = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, [System.Windows.Automation.ControlType]::RadioButton)
    $named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Option)
    return (Take ($Window.FindFirst($Scope::Descendants, (New-Object System.Windows.Automation.AndCondition($radio, $named)))))
}
function Click-Element($Element) {
    if ($null -eq $Element) { return $false }
    $box = $Element.Current.BoundingRectangle
    if ($box.Width -le 0) { return $false }
    [void][Rmw.Win]::SetCursorPos([int]($box.X + $box.Width / 2), [int]($box.Y + $box.Height / 2))
    Start-Sleep -Milliseconds 150
    [Rmw.Win]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
    [Rmw.Win]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 500
    return $true
}
# A ComboBox as a person uses it: open it, click the item.
function Pick($Window, [string] $Combo, [string] $Item) {
    if ($null -eq $Window) { return $false }
    $comboType = [System.Windows.Automation.ControlType]::ComboBox
    $named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Combo)
    $isCombo = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, $comboType)
    $box = $Window.FindFirst($Scope::Descendants, (New-Object System.Windows.Automation.AndCondition($named, $isCombo)))
    if (-not (Click-Element $box)) { return $false }
    # The open list's item: named so, and not a combo box (a closed one may show the same text).
    $condition = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Item)
    $choice = @($Window.FindAll($Scope::Descendants, $condition) |
        Where-Object { $_.Current.ControlType -ne $comboType -and $_.Current.BoundingRectangle.Width -gt 0 }) |
        Select-Object -Last 1
    return (Click-Element $choice)
}
# A switch, as Narrator finds it: of the elements with that name (its row's label has it too), the one
# that toggles; a click on the one that is not text when none says it toggles.
function Flip($Window, [string] $Name) {
    if ($null -eq $Window) { return $false }
    $condition = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Name)
    $elements = @($Window.FindAll($Scope::Descendants, $condition))
    foreach ($element in $elements) {
        $pattern = $null
        if ($element.TryGetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern, [ref]$pattern)) {
            $pattern.Toggle()
            Start-Sleep -Milliseconds 400
            return $true
        }
    }
    $other = $elements | Where-Object { $_.Current.ControlType -ne [System.Windows.Automation.ControlType]::Text } | Select-Object -First 1
    return (Click-Element $other)
}
function Named-Count($Window) {
    if ($null -eq $Window) { return 0 }
    $all = $Window.FindAll($Scope::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
    @($all | Where-Object { $_.Current.Name -ne '' }).Count
}
function Shot($Process, [string] $Name) {
    if ($Process.HasExited) { return }
    $Process.Refresh()
    $rect = New-Object Rmw.Win+RECT
    if (-not [Rmw.Win]::GetWindowRect($Process.MainWindowHandle, [ref] $rect)) { return }
    $width = $rect.Right - $rect.Left; $height = $rect.Bottom - $rect.Top
    if ($width -le 0 -or $height -le 0) { return }
    $bitmap = New-Object System.Drawing.Bitmap $width, $height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($rect.Left, $rect.Top, 0, 0, $bitmap.Size)
    $bitmap.Save((Join-Path $Out "settings-$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose(); $bitmap.Dispose()
}
# The window's pixels as they are on the screen now.
function Window-Bitmap($Process) {
    $Process.Refresh()
    $rect = New-Object Rmw.Win+RECT
    if (-not [Rmw.Win]::GetWindowRect($Process.MainWindowHandle, [ref] $rect)) { return $null }
    $bitmap = New-Object System.Drawing.Bitmap ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($rect.Left, $rect.Top, 0, 0, $bitmap.Size)
    $graphics.Dispose()
    return $bitmap
}
# How different two shots are: the average of |a - b| over a grid of points (0..255).
function Bitmap-Difference($A, $B) {
    if ($null -eq $A -or $null -eq $B -or $A.Width -ne $B.Width -or $A.Height -ne $B.Height) { return 255 }
    $total = 0.0; $count = 0
    for ($y = 4; $y -lt $A.Height - 4; $y += [math]::Max(1, [int]($A.Height / 40))) {
        for ($x = 4; $x -lt $A.Width - 4; $x += [math]::Max(1, [int]($A.Width / 40))) {
            $p = $A.GetPixel($x, $y); $q = $B.GetPixel($x, $y)
            $total += ([math]::Abs($p.R - $q.R) + [math]::Abs($p.G - $q.G) + [math]::Abs($p.B - $q.B)) / 3.0
            $count++
        }
    }
    return $total / [math]::Max(1, $count)
}
function Light-Apps { (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue).AppsUseLightTheme }

for ($i = 0; $i -lt 30 -and -not (Get-Process explorer -ErrorAction SilentlyContinue); $i++) { Start-Sleep 1 }

# ---- a rice to work with: light mode, a picture --------------------------------------------------------
$night = Join-Path $data 'rices\Night'
New-Item -ItemType Directory -Force (Join-Path $night 'assets') | Out-Null
$picture = New-Object System.Drawing.Bitmap 320, 180
$g = [System.Drawing.Graphics]::FromImage($picture); $g.Clear([System.Drawing.Color]::FromArgb(30, 40, 80)); $g.Dispose()
$picture.Save((Join-Path $night 'assets\night.png'), [System.Drawing.Imaging.ImageFormat]::Png); $picture.Dispose()
@'
schema = 1

[meta]
name = "Night"
author = "test"

[appearance]
mode = "light"

[[wallpaper.monitor]]
match = "all"
source = "assets/night.png"
'@ | Out-File (Join-Path $night 'rice.toml') -Encoding ascii
$r = Invoke-Rmw @('status') # starts the core for this data folder
Check 'settings:core' ($r.code -eq 0) ''

# ---- opening: cold, then warm (< 600 ms); closing ends the process ------------------------------
$cold = Start-Settings
Check 'settings:opens' $cold.shown ('{0:N0} ms (cold)' -f $cold.ms)
Start-Sleep -Seconds 2
Screen-Shot 'cold'
$cold.process.Refresh()
$responding = $cold.process.Responding
$title = $cold.process.MainWindowTitle
[void]$cold.process.CloseMainWindow()
$closed = Wait-Until { $cold.process.HasExited } 10
Check 'settings:closing-ends-it' $closed "responding=$responding title='$title'"
if (-not $closed) {
    Screen-Shot 'not-closed'
    Stop-Process -Id $cold.process.Id -Force -ErrorAction SilentlyContinue
    [void](Wait-Until { $cold.process.HasExited } 5)
}
$warm = Start-Settings
Check 'settings:opens-warm-under-600ms' ($warm.shown -and $warm.ms -lt 600) ('{0:N0} ms' -f $warm.ms)
$app = $warm.process
Start-Sleep -Seconds 2
$window = Window-Of $app
Check 'settings:uia-window' ($null -ne $window) ''

# ---- one instance --------------------------------------------------------------------------------------
$second = Start-Process $settingsExe "--data-dir `"$data`"" -PassThru
$secondGone = Wait-Until { $second.HasExited } 10
$front = [Rmw.Win]::GetForegroundWindow() -eq $app.MainWindowHandle
Check 'settings:one-instance' ($secondGone -and (Settings-Processes).Count -eq 1) "second exited=$secondGone, processes=$((Settings-Processes).Count), first in front=$front"

# ---- every page, by what Narrator reads ----------------------------------------------------------------
$pages = 'Home', 'Rices', 'Colors', 'Wallpaper', 'Cursors', 'Sounds', 'Icons', 'Lock screen', 'Bar', 'Widgets', 'Pet and island', 'Windows', 'Plugins', 'General', 'Hotkeys and rules', 'Diagnostics', 'About'
$reached = 0
# The window's own background, where no page draws: the same on every page of a rice without colors of its own
# (a rice without a bar left the Visual and Bar pages transparent, with what is behind showing through).
function Ground-Now {
    $shot = Window-Bitmap $app
    if ($null -eq $shot) { return $null }
    $color = $shot.GetPixel(14, 70)
    $shot.Dispose()
    return $color
}
$ground = $null
$seeThrough = @()
foreach ($page in $pages) {
    if (Go $window $page) {
        $reached++
        Start-Sleep -Milliseconds 800
        $now = Ground-Now
        if ($null -eq $ground) { $ground = $now }
        elseif ([math]::Abs($now.R - $ground.R) + [math]::Abs($now.G - $ground.G) + [math]::Abs($now.B - $ground.B) -gt 60) { $seeThrough += "$page $now" }
        Shot $app ($page -replace ' ', '-').ToLower()
    }
}
Check 'settings:every-page-by-name' ($reached -eq $pages.Count) "$reached of $($pages.Count)"
Check 'settings:every-page-is-solid' ($seeThrough.Count -eq 0) "home $ground; $($seeThrough -join '; ')"

# ---- every page at the smallest size: nothing runs past the window (v1.6: rows of fixed widths did, and
# the widgets editor drew its widgets over its buttons) ---------------------------------------------------
$handle0 = $app.MainWindowHandle
$rect0 = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect($handle0, [ref] $rect0)
[void][Rmw.Win]::SetWindowPos($handle0, [IntPtr]::Zero, $rect0.Left, $rect0.Top, 640, 480, 0x16) # NOMOVE|NOZORDER|NOACTIVATE: Windows keeps the minimum
Start-Sleep -Seconds 1
$small = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect($handle0, [ref] $small)
$outside = @()
$all = [System.Windows.Automation.Condition]::TrueCondition
foreach ($page in $pages) {
    if (-not (Go $window $page)) { $outside += "$page cannot be reached"; continue }
    Start-Sleep -Milliseconds 700
    foreach ($element in $window.FindAll($Scope::Descendants, $all)) {
        $box = $element.Current.BoundingRectangle
        if ($box.Width -le 0 -or [double]::IsInfinity($box.Right)) { continue }
        if ($box.Right -gt $small.Right + 2) {
            $outside += "$page/$($element.Current.Name) right=$([int]$box.Right)"
        }
    }
    Shot $app ("small-" + ($page -replace ' ', '-').ToLower())
}
Check 'settings:small-window-nothing-outside' ($outside.Count -eq 0) ("window right={0}; {1}" -f $small.Right, (($outside | Select-Object -First 12) -join '; '))
[void][Rmw.Win]::SetWindowPos($handle0, [IntPtr]::Zero, $rect0.Left, $rect0.Top, $rect0.Right - $rect0.Left, $rect0.Bottom - $rect0.Top, 0x14)
Start-Sleep -Seconds 1

[void](Go $window 'Rices')
Start-Sleep -Seconds 1
$named = Named-Count $window
Check 'settings:rices-readable' ((Find-Named $window 'Apply Night') -ne $null -and $named -ge 20) "$named named elements"
# M8: packages in and out (the packages suite works them through the core and the CLI).
Check 'settings:import-and-share' ((Find-Named $window 'Import a .rice…') -ne $null -and (Find-Named $window 'Share Night as a .rice file') -ne $null) ''
[void](Go $window 'Plugins')
Start-Sleep -Milliseconds 500
Check 'settings:install-from-file' ((Find-Named $window 'Install from a file…') -ne $null) ''
# The ones that come with the app: one click, and it is there with what its card said it uses.
Check 'settings:samples-are-there' ((Find-Named $window 'Use: Clock with the date') -ne $null -and (Find-Named $window 'Use: Battery') -ne $null) ''
$sample = Press $window 'Use: Clock with the date'
# On the bar; or, with a look that has none, the page says so and makes one.
$there = Wait-Until { $null -ne (Find-Named $window 'Adjust: Clock with the date') -or $null -ne (Find-Named $window 'Make a bar with it') } 20
Check 'settings:a-sample-is-one-click' ($sample -and $there) (Invoke-Rmw @('plugin', 'list')).output
Check 'settings:an-installed-one-is-no-sample' ((Find-Named $window 'Use: Clock with the date') -eq $null) ''
Shot $app 'plugins-installed'
Invoke-Rmw @('plugin', 'remove', 'io.github.angellm2.clock') | Out-Null
# The packs of sounds: each one is chosen and heard from its card.
[void](Go $window 'Sounds')
Start-Sleep -Milliseconds 700
Check 'settings:sound-packs' ((Find-Named $window 'Hear Glass') -ne $null -and (Find-Named $window 'Glass. Struck glass and small bells') -ne $null) ''
# M11: Start in the editor's Taskbar page (with a rice to edit), the Win key in Settings.
[void](Go $window 'General')
Start-Sleep -Milliseconds 500
Check 'settings:win-key-switch' ((Find-Named $window "The Win key opens Ricing Manager's Start") -ne $null) ''
# M13: tiling on from its page (rmw-tiler starts; this window gets tiled too), then off (it leaves and
# every window, this one included, goes back).
[void](Go $window 'Windows')
Start-Sleep -Milliseconds 500
# The rows of keys are further down: Slint shows Narrator only what is in sight, so the page is scrolled
# to them first (the wheel over the page, not over a box), then back up for what follows.
$organize = Find-Named $window 'Organize the windows'
$pageBox = if ($organize) { $organize.Current.BoundingRectangle } else { $null }
if ($pageBox) {
    [void][Rmw.Win]::SetCursorPos([int]($pageBox.X + 40), [int]($pageBox.Y + $pageBox.Height + 60))
    Start-Sleep -Milliseconds 150
    foreach ($notch in 1..14) { [Rmw.Win]::mouse_event(0x0800, 0, 0, [uint32]4294967176, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
}
$tilingPage = Wait-Until { $null -ne (Find-Named $window 'Focus the window on the left') } 5
if ($pageBox) {
    foreach ($notch in 1..24) { [Rmw.Win]::mouse_event(0x0800, 0, 0, 120, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40 }
    Start-Sleep -Milliseconds 300
}
$tilingPage = $tilingPage -and $null -ne (Find-Named $window 'Organize the windows')
$tilingDetail = ''
if (-not $tilingPage) {
    $all = $window.FindAll($Scope::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
    $tilingDetail = (@($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ -match 'window|janela|key|tecla|Focus|Focar|problem|Not saved' }) | Select-Object -First 30) -join ' | '
    Shot $app 'tiling-page-missing'
}
Check 'settings:tiling-page' $tilingPage $tilingDetail
$settingsToml = Join-Path $data 'config\settings.toml'
[void](Flip $window 'Organize the windows')
$tilingOn = Wait-Until { (Test-Path $settingsToml) -and ((Get-Content $settingsToml -Raw) -match '(?m)^enabled = true') -and $null -ne (Get-Process rmw-tiler -ErrorAction SilentlyContinue) } 15
Check 'settings:tiling-on' $tilingOn ((Get-Content $settingsToml -Raw -ErrorAction SilentlyContinue) -replace "`n", ' ')
Start-Sleep -Seconds 1
Shot $app 'tiling-on'
[void](Flip $window 'Organize the windows')
$tilingOff = Wait-Until { $null -eq (Get-Process rmw-tiler -ErrorAction SilentlyContinue) } 15
Check 'settings:tiling-off' $tilingOff ((Get-Content $settingsToml -Raw -ErrorAction SilentlyContinue) -replace "`n", ' ')
[void](Go $window 'Rices')
Start-Sleep -Milliseconds 500

# ---- edit a rice, apply it: dark mode -------------------------------------------------------------------
$light = Light-Apps
Check 'settings:edit-opens' (Press $window 'Edit Night') ''
Start-Sleep -Seconds 1
Shot $app 'edit-appearance'
[void][Rmw.Win]::SetForegroundWindow($app.MainWindowHandle)
$picked = Choose $window 'Dark'
$changed = Wait-Until { (Get-Content (Join-Path $night 'rice.toml') -Raw) -match 'mode = "dark"' } 5
Note 'picked' "$picked"
Check 'settings:edit-saves-the-rice' $changed ((Get-Content (Join-Path $night 'rice.toml') -Raw) -replace "`r?`n", ' | ')
Check 'settings:apply' (Press $window 'Apply') ''
$dark = Wait-Until { (Light-Apps) -eq 0 } 20
Check 'settings:applied-dark' $dark "AppsUseLightTheme before=$light after=$(Light-Apps)"
Start-Sleep -Seconds 1
Shot $app 'applied'

# ---- my current look as a rice -----------------------------------------------------------------------
[void](Go $window 'Rices')
Check 'settings:export' (Press $window 'Save my current look as a rice') ''
$exported = Wait-Until { Test-Path (Join-Path $data 'rices\My look\rice.toml') } 20
Check 'settings:exported' $exported ((Get-ChildItem (Join-Path $data 'rices') -Name) -join ', ')

# ---- a hotkey -------------------------------------------------------------------------------------------
[void](Go $window 'Hotkeys and rules')
Check 'settings:hotkey-add' (Press $window 'Add a hotkey') ''
$hotkey = Wait-Until { (Test-Path (Join-Path $data 'config\settings.toml')) -and ((Get-Content (Join-Path $data 'config\settings.toml') -Raw) -match '\[\[hotkey\]\]') } 10
Check 'settings:hotkey-saved' $hotkey ''
$status = Wait-Until { (Invoke-Rmw @('status')).output -match '1 hotkey' } 10
Check 'settings:hotkey-in-the-core' $status ''
Shot $app 'hotkeys-after'
# Pressed in its box, a combination writes itself (it had to be typed: "Ctrl+Alt+K").
$isEdit = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, [System.Windows.Automation.ControlType]::Edit)
$isKeys = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, 'Keys')
$isBox = New-Object System.Windows.Automation.AndCondition($isEdit, $isKeys)
[void](Wait-Until { $null -ne $window.FindFirst($Scope::Descendants, $isBox) } 5)
$keysBox = $window.FindFirst($Scope::Descendants, $isBox)
[void][Rmw.Win]::SetForegroundWindow($app.MainWindowHandle)
$clicked = Click-Element $keysBox
Chord @(0x11, 0x12, 0x4B) # Ctrl+Alt+K
$pressed = Wait-Until { (Get-Content (Join-Path $data 'config\settings.toml') -Raw) -match 'keys = "Ctrl\+Alt\+K"' } 8
Check 'settings:hotkey-pressed' $pressed ("box found=$($null -ne $keysBox), clicked=$clicked; " + ((Get-Content (Join-Path $data 'config\settings.toml') -Raw) -replace "`r?`n", ' | '))

# ---- launch.app: an installed app, by its id ------------------------------------------------------
$apps = @((Invoke-Rmw @('apps')).output -split "`r?`n" | Where-Object { $_ -match '\s->\s' })
$wanted = 'Notepad', 'Paint', 'Calculator', 'Windows PowerShell', 'Command Prompt', 'Terminal', 'Registry Editor',
    'Character Map', 'Windows Tools', 'Control Panel', 'Task Manager'
$picked = $null
foreach ($name in $wanted) {
    $picked = $apps | Where-Object { $_ -match ('^' + [regex]::Escape($name) + '\s+->') } | Select-Object -First 1
    if ($picked) { break }
}
Check 'settings:apps-listed' ($apps.Count -gt 3 -and $null -ne $picked) ("$($apps.Count) apps: " + (($apps | Select-Object -First 12) -join ' | '))
if ($picked -match '->\s+(\S.*)$') {
    $id = $Matches[1].Trim()
    $since = Get-Date
    $before = @(Get-Process | ForEach-Object Id)
    $r = Invoke-Rmw @('action', 'launch.app', '--app', $id)
    $new = $null
    $opened = Wait-Until {
        $script:new = @(Get-Process | Where-Object { $before -notcontains $_.Id -and $_.Name -notmatch '^(rmw|conhost|svchost|RuntimeBroker|dllhost|backgroundTaskHost|smartscreen)' })
        $script:new.Count -gt 0
    } 15
    Check 'settings:launch-app' ($r.code -eq 0 -and $opened) "$picked -> $($r.output) new: $(($script:new | ForEach-Object Name) -join ', ')"
    $script:new | Stop-Process -Force -ErrorAction SilentlyContinue
}
$r = Invoke-Rmw @('action', 'launch.app', '--app', 'C:\Windows\System32\cmd.exe')
Check 'settings:launch-app-only-installed' ($r.code -ne 0) $r.output

# ---- M12: effects, particles and Wallpaper Engine, in the editor ------------------------------------------
# A Wallpaper Engine wallpaper where Steam would say it is (this Sandbox has no Steam): a scene, so its
# GIF preview stands in for it.
$steam = Join-Path $Work 'steam'
$item = Join-Path $steam 'steamapps\workshop\content\431960\111'
New-Item -ItemType Directory -Force $item | Out-Null
$gif = New-Object System.Drawing.Bitmap 160, 90
$g = [System.Drawing.Graphics]::FromImage($gif); $g.Clear([System.Drawing.Color]::FromArgb(200, 120, 220)); $g.Dispose()
$gif.Save((Join-Path $item 'preview.gif'), [System.Drawing.Imaging.ImageFormat]::Gif); $gif.Dispose()
'{"title":"Witch Academy","type":"scene","file":"scene.json","preview":"preview.gif","workshopid":"111"}' | Out-File (Join-Path $item 'project.json') -Encoding ascii
'{}' | Out-File (Join-Path $item 'scene.json') -Encoding ascii
New-Item -Path 'HKCU:\Software\Valve\Steam' -Force | Out-Null
Set-ItemProperty 'HKCU:\Software\Valve\Steam' -Name SteamPath -Value ($steam -replace '\\', '/')
$nightToml = Join-Path $night 'rice.toml'
function Night-Text { Get-Content $nightToml -Raw -ErrorAction SilentlyContinue }

[void](Go $window 'Rices')
[void](Press $window 'Edit Night')
[void](Go $window 'Wallpaper')
Start-Sleep -Seconds 1
# Tall enough for the whole page: what a person scrolls to, UI Automation sees.
$tall = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect($app.MainWindowHandle, [ref] $tall)
[void][Rmw.Win]::SetWindowPos($app.MainWindowHandle, [IntPtr]::Zero, $tall.Left, 0, $tall.Right - $tall.Left, 2400, 0x14)
Start-Sleep -Seconds 1
$selected = Press $window 'Every monitor' # its rule
Start-Sleep -Milliseconds 800
$saturation = Find-Named $window 'Saturation'
$names = @($window.FindAll($Scope::Descendants, [System.Windows.Automation.Condition]::TrueCondition) |
    ForEach-Object { $_.Current.Name } | Where-Object { $_ -ne '' } | Select-Object -Unique)
Note 'wallpapers-page' ("rule pressed: $selected; " + (($names | Select-Object -First 80) -join ' | '))
Check 'settings:effects-shown' ($null -ne $saturation -and $null -ne (Find-Named $window 'Vignette') -and $null -ne (Find-Named $window 'Add particles')) ''
# The slider itself (its row's label has the same name): set as Narrator would, else by keyboard.
$isSlider = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, [System.Windows.Automation.ControlType]::Slider)
$named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, 'Saturation')
$slider = $window.FindFirst($Scope::Descendants, (New-Object System.Windows.Automation.AndCondition($isSlider, $named)))
$set = $false
try {
    $range = $slider.GetCurrentPattern([System.Windows.Automation.RangeValuePattern]::Pattern)
    $range.SetValue(0.0)
    $set = 'range value'
}
catch {
    try {
        $slider.SetFocus()
        Start-Sleep -Milliseconds 200
        [System.Windows.Forms.SendKeys]::SendWait('{HOME}')
        Start-Sleep -Milliseconds 200
        if ((Get-Content $nightToml -Raw) -notmatch 'saturation') { [System.Windows.Forms.SendKeys]::SendWait('{LEFT}') }
        $set = "keyboard ($_)"
    }
    catch { $set = "$_" }
}
Note 'saturation-set' "$set"
Check 'settings:effect-saved' (Wait-Until { (Night-Text) -match 'effects = \{ saturation = 0\.0 \}' } 5) ((Night-Text) -replace "`r?`n", ' | ')
Check 'settings:particles-added' ((Press $window 'Add particles') -and (Wait-Until { (Night-Text) -match 'kind = "sparkles"' } 5)) ((Night-Text) -replace "`r?`n", ' | ')
Shot $app 'wallpapers-live'

Check 'settings:engine-opens' (Press $window 'Use a wallpaper from Wallpaper Engine') ''
$listed = Wait-Until { $null -ne (Find-Named $window 'Use Witch Academy') } 10
Check 'settings:engine-lists-steams' $listed ''
Shot $app 'wallpaper-engine'
[void](Press $window 'Use Witch Academy')
$used = Wait-Until { (Night-Text) -match 'source = "assets/wallpapers/Witch Academy\.png"' -and (Night-Text) -match 'shareable = false' } 10
Check 'settings:engine-used' $used ((Night-Text) -replace "`r?`n", ' | ')
Check 'settings:engine-picture-converted' (Test-Path (Join-Path $night 'assets\wallpapers\Witch Academy.png')) ''
Check 'settings:engine-scene-gets-a-zoom' ((Night-Text) -match 'zoom = 0\.3') ''
[void](Go $window 'Rices')
Start-Sleep -Milliseconds 800
Check 'settings:engine-rice-not-shareable' ($null -ne (Find-Named $window 'Apply Night') -and $null -eq (Find-Named $window 'Share Night as a .rice file')) ''
$r = Invoke-Rmw @('pack', $night)
Check 'settings:engine-rice-not-packed' ($r.code -ne 0 -and $r.output -match 'Wallpaper Engine') $r.output
[void](Press $window 'Edit Night')
# The engine's picture is in the rice, and not on the screen: opened again, the editor says so.
Check 'settings:waits-to-be-applied' (Wait-Until { $null -ne (Find-Named $window 'Apply') } 6) ''
# M11: Start, in the Bar page (the window is still tall: everything is in view). It is the bar's, and this rice has
# none: the ready ones are right there, and picking one gives it one.
[void](Go $window 'Bar')
Start-Sleep -Milliseconds 800
Check 'settings:ready-bar' ((Press $window 'Dock') -and (Wait-Until { (Night-Text) -match 'style = "dock"' } 6)) ''
# (The rice is applied: its bar comes, and Windows fits the window in what is left of the screen. Tall again.)
Start-Sleep -Milliseconds 2500
[void][Rmw.Win]::SetWindowPos($app.MainWindowHandle, [IntPtr]::Zero, $tall.Left, 0, $tall.Right - $tall.Left, 2400, 0x14)
Start-Sleep -Milliseconds 1200
# A bar that takes the place of Windows' has our Start by itself: only the other one is written.
$theirs = Choose $window "Windows'"
Check 'settings:start-windows-saved' ($theirs -and (Wait-Until { (Night-Text) -match '\[start\]\s+menu = "windows"' } 6)) ((Night-Text) -replace "`r?`n", ' | ')
$startPicked = Choose $window "Ricing Manager's"
Check 'settings:start-ours-saved' ($startPicked -and (Wait-Until { (Night-Text) -notmatch 'menu = "windows"' } 6)) ((Night-Text) -replace "`r?`n", ' | ')
Check 'settings:start-pin-button' ($null -ne (Find-Named $window 'Pin an app to Start…')) ''
Shot $app 'taskbar-start'
Check 'settings:apply-live' (Press $window 'Apply') ''
[void][Rmw.Win]::SetWindowPos($app.MainWindowHandle, [IntPtr]::Zero, $tall.Left, $tall.Top, $tall.Right - $tall.Left, $tall.Bottom - $tall.Top, 0x14)
Check 'settings:live-wallpaper-runs' (Wait-Until { $null -ne (Get-Process rmw-wallpaper -ErrorAction SilentlyContinue) } 20) ((Invoke-Rmw @('status')).output)
Start-Sleep -Seconds 2
Screen-Shot 'live-witch'

# ---- the budget -----------------------------------------------------------------------------------------
$privateMb = if ($app.HasExited) { -1 } else { $app.Refresh(); $app.PrivateMemorySize64 / 1MB }
Check 'settings:memory-under-120mb' ($privateMb -gt 0 -and $privateMb -le 120) ('{0:N1} MB private after every page' -f $privateMb)

# ---- closing frees everything ----------------------------------------------------------------------------
if (-not $app.HasExited) { [void]$app.CloseMainWindow() }
Check 'settings:closed' (Wait-Until { $app.HasExited } 10) ''
Check 'settings:nothing-left' ((Wait-Until { (Settings-Processes).Count -eq 0 } 5)) ((Settings-Processes | ForEach-Object { "pid $($_.Id) started $($_.StartTime.ToString('HH:mm:ss')) window '$($_.MainWindowTitle)'" }) -join '; ')

# ---- 200% ------------------------------------------------------------------------------------------------
$big = Start-Settings @{ SLINT_SCALE_FACTOR = '2' }
Check 'settings:opens-at-200%' $big.shown ''
Start-Sleep -Seconds 2
Shot $big.process 'scale-200'
if (-not $big.process.HasExited) { [void]$big.process.CloseMainWindow() }
[void](Wait-Until { $big.process.HasExited } 10)

# ---- in Portuguese (settings.toml [ui] language) ----------------------------------------------------
Add-Content (Join-Path $data 'config\settings.toml') "`n[ui]`nlanguage = `"pt-BR`"`n"
$pt = Start-Settings
Start-Sleep -Seconds 2
$ptWindow = Window-Of $pt.process
$ptHome = $null -ne (Find-Named $ptWindow 'Início')
Shot $pt.process 'pt-br-home'
Check 'settings:portuguese' ($ptHome -and (Press $ptWindow 'Configurações') -and $null -ne (Find-Named $ptWindow 'Atalhos e regras')) ''
[void](Press-Tab $ptWindow 'Na tela')
[void](Press-Tab $ptWindow 'Barra')
Start-Sleep -Seconds 1
Shot $pt.process 'pt-br-taskbar'
if (-not $pt.process.HasExited) { [void]$pt.process.CloseMainWindow() }
[void](Wait-Until { $pt.process.HasExited } 10)

# ---- off the screen and back, minimized and back: nothing goes missing ---------------------------------
# (The real-PC test saw the window turn transparent after it had been partly off the screen.)
$moving = Start-Settings
Start-Sleep -Seconds 2
$app2 = $moving.process
# The main window, not a helper the process made first.
[void](Wait-Until {
    $app2.Refresh()
    $probe = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::GetWindowRect($app2.MainWindowHandle, [ref] $probe)
    ($probe.Right - $probe.Left) -gt 300
} 10)
$handle = $app2.MainWindowHandle
$rect = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect($handle, [ref] $rect)
$before = Window-Bitmap $app2
$away = [int](($rect.Right - $rect.Left) * 0.6)
foreach ($step in @(@(-$away, 0), @(0, 0), @(0, 500), @(0, 0))) {
    # SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
    [void][Rmw.Win]::SetWindowPos($handle, [IntPtr]::Zero, $rect.Left + $step[0], $rect.Top + $step[1], 0, 0, 0x15)
    Start-Sleep -Milliseconds 700
}
$after = Window-Bitmap $app2
$moved = Bitmap-Difference $before $after
if ($moved -ge 6) { $after.Save((Join-Path $Out 'settings-after-off-screen.png')) }
Check 'settings:whole-after-off-screen' ($moved -lt 6) ('{0:N1} average difference' -f $moved)
[void][Rmw.Win]::ShowWindow($handle, 6)  # SW_MINIMIZE
Start-Sleep -Milliseconds 700
[void][Rmw.Win]::ShowWindow($handle, 9)  # SW_RESTORE
# Back where it was, at its size (Windows animates the restore).
[void](Wait-Until {
    $now = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::GetWindowRect($handle, [ref] $now)
    $now.Left -eq $rect.Left -and $now.Top -eq $rect.Top -and ($now.Right - $now.Left) -eq ($rect.Right - $rect.Left)
} 5)
Start-Sleep -Milliseconds 600
$afterRestore = Window-Bitmap $app2
$restored = Bitmap-Difference $before $afterRestore
$now = New-Object Rmw.Win+RECT
[void][Rmw.Win]::GetWindowRect($handle, [ref] $now)
$where = "before {0},{1} {2}x{3}; after {4},{5} {6}x{7}; iconic={8}" -f $rect.Left, $rect.Top, ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top),
    $now.Left, $now.Top, ($now.Right - $now.Left), ($now.Bottom - $now.Top), [Rmw.Win]::IsIconic($handle)
if ($restored -ge 6) {
    if ($null -ne $afterRestore) { $afterRestore.Save((Join-Path $Out 'settings-after-minimize.png')) }
    Screen-Shot 'after-minimize-screen'
}
Check 'settings:whole-after-minimize' ($restored -lt 6) ('{0:N1} average difference; {1}' -f $restored, $where)
[void][Rmw.Win]::SetForegroundWindow($handle)

# Another virtual desktop and back (v1.6 on the owner's PC: all white until a page changed). Ctrl+Win+D
# makes a desktop and goes there; Ctrl+Win+F4 closes it and comes back.
Start-Sleep -Milliseconds 800
$beforeDesktop = Window-Bitmap $app2
Chord @(0x11, 0x5B, 0x44) # Ctrl+Win+D
Start-Sleep -Seconds 2
Chord @(0x11, 0x5B, 0x73) # Ctrl+Win+F4
Start-Sleep -Seconds 2
[void][Rmw.Win]::SetForegroundWindow($handle)
Start-Sleep -Milliseconds 800
$afterDesktop = Window-Bitmap $app2
$switched = Bitmap-Difference $beforeDesktop $afterDesktop
if ($switched -ge 6) {
    if ($null -ne $afterDesktop) { $afterDesktop.Save((Join-Path $Out 'settings-after-desktop.png')) }
    Screen-Shot 'after-desktop-screen'
}
Check 'settings:whole-after-desktop-switch' ($switched -lt 6) ('{0:N1} average difference' -f $switched)

# Ricing Manager exits (the tray's Exit, `rmw shutdown`): the window closes with it, and nothing starts
# the core again (v1.6: the open window did, 3 s later, and an uninstall could not delete its data).
$r = Invoke-Rmw @('shutdown')
Check 'settings:exit-closes-the-window' (Wait-Until { $app2.HasExited } 10) $r.output
Start-Sleep -Seconds 5
Check 'settings:exit-stays-exited' (-not (Get-Process rmw-core -ErrorAction SilentlyContinue)) ''

if (-not $app2.HasExited) { [void]$app2.CloseMainWindow() }
[void](Wait-Until { $app2.HasExited } 10)

# Who asks a program to close may ask the hidden window its loop listens on (v3.2.0 went deaf, and stayed until it was
# ended by force: an update after that took half a minute).
Add-Type -Namespace Rmw -Name Loop -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr FindWindowW(string cls, System.IntPtr title);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool PostMessageW(System.IntPtr window, uint message, System.IntPtr w, System.IntPtr l);
'@
$app3 = Start-Settings
Start-Sleep -Seconds 4
$loop = [Rmw.Loop]::FindWindowW('Winit Thread Event Target', [IntPtr]::Zero)
if ($loop -ne [IntPtr]::Zero) { [void][Rmw.Loop]::PostMessageW($loop, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
Check 'settings:closes-however-it-is-asked' ($loop -ne [IntPtr]::Zero -and (Wait-Until { @(Settings-Processes).Count -eq 0 } 10)) "the loop's window: $loop; still there: $(@(Settings-Processes).Count)"
@(Settings-Processes) | Stop-Process -Force -ErrorAction SilentlyContinue

$r = Invoke-Rmw @('restore', '--original', '--wait')
Invoke-Rmw @('shutdown') | Out-Null
Start-Sleep -Seconds 2
if (Test-Path (Join-Path $data 'logs')) { Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'logs') -Recurse -Force }

$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'settings.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
