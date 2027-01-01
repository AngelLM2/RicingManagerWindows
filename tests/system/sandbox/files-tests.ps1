<#
    System tests of rmw-files, our own file explorer window. Run ONLY inside Windows Sandbox
    (run-in-sandbox.ps1 -Suite files): it makes, moves and deletes files, and takes the mouse.

    Done as a person does it: the mouse and the keyboard, and then a look at the disk. Explorer, the
    clipboard and dragging are the real ones. The pictures (files-*.png) are for a look.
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
    Write-Host ('{0} {1} {2}' -f ($(if ($Condition) { 'PASS' } else { 'FAIL' })), $Name, $Detail)
}
function Note([string] $Name, [string] $Detail) {
    $results.Add([pscustomobject]@{ name = "info:$Name"; ok = $true; detail = $Detail })
    Write-Host "info $Name $Detail"
}
trap {
    Check 'script:error' $false ($_.Exception.ToString() + ' at ' + $_.InvocationInfo.PositionMessage)
    continue
}

$rmw = Join-Path $Bin 'rmw.exe'
$filesExe = Join-Path $Bin 'rmw-files.exe'
$data = Join-Path $Work 'data'

Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type -Namespace Rmw -Name Hand -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern System.IntPtr GetForegroundWindow();
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(System.IntPtr window, out uint process);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool MoveWindow(System.IntPtr window, int x, int y, int width, int height, bool paint);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool IsWindowVisible(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool ShowWindow(System.IntPtr window, int command);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool PostMessageW(System.IntPtr window, uint message, System.IntPtr w, System.IntPtr l);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)] public static extern System.IntPtr FindWindowExW(System.IntPtr parent, System.IntPtr after, string type, string title);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)] public static extern int GetWindowTextW(System.IntPtr window, System.Text.StringBuilder text, int most);
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)] public static extern int GetClassNameW(System.IntPtr window, System.Text.StringBuilder text, int most);
'@
[void][Rmw.Hand]::SetProcessDPIAware()
$UIA = [System.Windows.Automation.AutomationElement]
$Scope = [System.Windows.Automation.TreeScope]
$Kinds = [System.Windows.Automation.ControlType]

function Invoke-Rmw([string[]] $Arguments) {
    $output = $null | & $rmw @Arguments --data-dir $data 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds = 6) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 60
    }
    return [bool](& $Condition)
}
function Shot([string] $Name) {
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen(0, 0, 0, 0, $bitmap.Size)
    $bitmap.Save((Join-Path $Out "files-$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose(); $bitmap.Dispose()
}
function Title-Of([IntPtr] $Window) { $t = New-Object Text.StringBuilder 300; [void][Rmw.Hand]::GetWindowTextW($Window, $t, 300); $t.ToString() }
# The windows of rmw-files, the newest first (winit's class; its other window is never shown to anyone).
function Our-Windows {
    $h = [IntPtr]::Zero
    while (($h = [Rmw.Hand]::FindWindowExW([IntPtr]::Zero, $h, 'Window Class', [NullString]::Value)) -ne [IntPtr]::Zero) {
        $id = [uint32]0; [void][Rmw.Hand]::GetWindowThreadProcessId($h, [ref]$id)
        if ([Rmw.Hand]::IsWindowVisible($h) -and (Get-Process -Id $id -ErrorAction SilentlyContinue).Name -eq 'rmw-files') { $h }
    }
}
function Ours { @(Get-Process rmw-files -ErrorAction SilentlyContinue) }
function Memory { $p = Ours | Select-Object -First 1; if ($p) { [math]::Round($p.PrivateMemorySize64 / 1MB, 1) } else { 0 } }
function Open-Files([string] $Folder = '') {
    $arguments = @('--data-dir', "`"$data`""); if ($Folder) { $arguments += "`"$Folder`"" }
    $before = @(Our-Windows).Count
    Start-Process $filesExe -ArgumentList $arguments | Out-Null
    [void](Wait-Until { @(Our-Windows).Count -gt $before } 15)
    $script:window = @(Our-Windows)[0]
    Start-Sleep -Milliseconds 900
    $script:root = if ($script:window) { $UIA::FromHandle($script:window) } else { $null }
}
function Close-All {
    foreach ($h in @(Our-Windows)) { [void][Rmw.Hand]::PostMessageW($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
    [void](Wait-Until { (Ours).Count -eq 0 } 8)
}
function Named([string] $Name, $Kind = $null, $From = $script:root) {
    $named = New-Object System.Windows.Automation.PropertyCondition($UIA::NameProperty, $Name)
    if ($Kind) { $named = New-Object System.Windows.Automation.AndCondition($named, (New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, $Kind))) }
    try { $From.FindFirst($Scope::Descendants, $named) } catch { $null }
}
function File-Item([string] $Name) { Named $Name $Kinds::ListItem }
function Files-Shown { $kind = New-Object System.Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, $Kinds::ListItem); @($script:root.FindAll($Scope::Descendants, $kind) | ForEach-Object { $_.Current.Name }) }
function Says([string] $Part) { @($script:root.FindAll($Scope::Descendants, [System.Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.Name -like "*$Part*" }).Count -gt 0 }
function Middle($Element) { $b = $Element.Current.BoundingRectangle; , @([int]($b.X + $b.Width / 2), [int]($b.Y + $b.Height * 0.4)) }
function Point([int] $X, [int] $Y) { [void][Rmw.Hand]::SetCursorPos($X, $Y); [Rmw.Hand]::mouse_event(1, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 70 }
function Down { [Rmw.Hand]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero) }
function Up { [Rmw.Hand]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero) }
function Click-At([int] $X, [int] $Y, [switch] $Right, [switch] $Twice) {
    Point $X $Y
    if ($Right) { [Rmw.Hand]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 30; [Rmw.Hand]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero) }
    else { foreach ($n in 1..$(if ($Twice) { 2 } else { 1 })) { Down; Start-Sleep -Milliseconds 25; Up; Start-Sleep -Milliseconds 45 } }
    Start-Sleep -Milliseconds 350
}
function Click-File([string] $Name, [switch] $Right, [switch] $Twice) {
    if (-not (Wait-Until { $null -ne (File-Item $Name) } 5)) { Note 'not-in-sight' $Name; return }
    $at = Middle (File-Item $Name); Click-At $at[0] $at[1] -Right:$Right -Twice:$Twice
}
# Written only to rmw-files and its dialogs: a console that came to the front would take a Ctrl+C for itself.
function Ours-In-Front {
    $id = [uint32]0; [void][Rmw.Hand]::GetWindowThreadProcessId([Rmw.Hand]::GetForegroundWindow(), [ref]$id)
    return [bool](Ours | Where-Object Id -eq $id)
}
function Keys([string] $Text) {
    if (-not (Ours-In-Front) -and $script:window) { [void][Rmw.Hand]::SetForegroundWindow($script:window); Start-Sleep -Milliseconds 250 }
    if (-not (Ours-In-Front)) { Note 'keys-not-sent' $Text; return }
    [System.Windows.Forms.SendKeys]::SendWait($Text); Start-Sleep -Milliseconds 350
}
function Key([byte] $Code, [switch] $Release) { [Rmw.Hand]::keybd_event($Code, 0, $(if ($Release) { 2 } else { 0 }), [UIntPtr]::Zero); Start-Sleep -Milliseconds 40 }
function Drag([int] $X, [int] $Y, [int] $ToX, [int] $ToY, [string] $Picture = '') {
    Point $X $Y; Start-Sleep -Milliseconds 150; Down; Start-Sleep -Milliseconds 120
    foreach ($step in 1..26) { Point ([int]($X + ($ToX - $X) * $step / 26)) ([int]($Y + ($ToY - $Y) * $step / 26)) }
    Start-Sleep -Milliseconds 400; if ($Picture) { Shot $Picture }
    Up; Start-Sleep -Milliseconds 700
}
function Clean-Spot { # where there is no file: under the last row
    $b = $script:root.Current.BoundingRectangle; , @([int]($b.X + $b.Width - 40), [int]($b.Y + $b.Height - 30))
}
function Write-Settings([string] $More = '') {
    New-Item -ItemType Directory -Force (Join-Path $data 'config') | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'config\settings.toml'), "schema = 1`n[ui]`nlanguage = `"en`"`n[updates]`nmode = `"off`"`n$More", (New-Object Text.UTF8Encoding $false))
}

# ---- a person's files ------------------------------------------------------------------------------------
Write-Settings
$pics = Join-Path $Work 'Photos'; $trip = Join-Path $pics 'Trip'; $empty = Join-Path $pics 'Empty'; $many = Join-Path $Work 'Many'
New-Item -ItemType Directory -Force $trip, $empty, $many, (Join-Path $trip 'Beach\Day 2') | Out-Null
foreach ($n in 1..36) {
    $b = New-Object System.Drawing.Bitmap 1600, 1067; $g = [System.Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'
    $r = New-Object System.Random ($n * 7)
    $sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush((New-Object System.Drawing.Rectangle 0, 0, 1600, 1067), [System.Drawing.Color]::FromArgb($r.Next(60, 255), $r.Next(90, 220), $r.Next(140, 255)), [System.Drawing.Color]::FromArgb($r.Next(120, 255), $r.Next(60, 200), $r.Next(60, 200)), 90)
    $g.FillRectangle($sky, 0, 0, 1600, 1067); $g.FillEllipse([System.Drawing.Brushes]::Cornsilk, $r.Next(150, 1200), 120, 190, 190)
    foreach ($k in 0..2) {
        $hill = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(70 - $k * 20 + $r.Next(40), 90 - $k * 22 + $r.Next(50), 110 - $k * 25 + $r.Next(50)))
        $points = @([System.Drawing.PointF]::new(0, 1067)) + @(0..16 | ForEach-Object { [System.Drawing.PointF]::new($_ * 100, 620 + $k * 130 + 90 * [math]::Sin($_ * 0.5 + $n + $k * 2)) }) + @([System.Drawing.PointF]::new(1600, 1067))
        $g.FillPolygon($hill, [System.Drawing.PointF[]]$points)
    }
    $b.Save((Join-Path $pics "photo $n.jpg"), [System.Drawing.Imaging.ImageFormat]::Jpeg); $g.Dispose(); $b.Dispose()
}
[IO.File]::WriteAllText((Join-Path $pics 'notes.txt'), 'hello'); [IO.File]::WriteAllText((Join-Path $pics 'budget.csv'), 'a,b')
[IO.File]::WriteAllText((Join-Path $trip 'Beach\Day 2\hidden treasure.txt'), 'x')
foreach ($n in 1..10000) { [IO.File]::WriteAllText("$many\file $n.txt", '') }
$explorerKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced'
Set-ItemProperty $explorerKey HideFileExt 0 -Type DWord
(New-Object -ComObject Shell.Application).MinimizeAll(); Start-Sleep -Seconds 1

# ---- opening, and how much it holds (before UI Automation, which makes it hold more) ------------------------
$clock = [System.Diagnostics.Stopwatch]::StartNew()
Start-Process $filesExe -ArgumentList '--data-dir', "`"$data`"", "`"$pics`"" | Out-Null
$up = Wait-Until { @(Our-Windows).Count -eq 1 } 20
Check 'files:opens' $up "$($clock.ElapsedMilliseconds) ms, the first time"
Start-Sleep -Seconds 4
$script:window = @(Our-Windows)[0]
Shot 'pictures'
if (-not $up) { # nothing of the rest can be told
    $results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'files.json') -Encoding utf8
    exit 1
}
$memory = Memory
$b = $null; $screen = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
Point ([int]($screen.Width / 2)) ([int]($screen.Height / 2))
foreach ($n in 1..14) { [Rmw.Hand]::mouse_event(0x0800, 0, 0, [uint32]4294967176, [UIntPtr]::Zero); Start-Sleep -Milliseconds 120 }
Start-Sleep -Seconds 2; Shot 'scrolled'
$after = Memory
Note 'memory' "$memory MB with a folder of pictures, $after MB after going through it"
Check 'files:memory-under-60-MB' ($memory -lt 60 -and $after -lt 60) "$memory and $after MB private"
$idle = (Ours)[0].TotalProcessorTime.TotalMilliseconds; Start-Sleep -Seconds 4
Check 'files:rests' (((Ours)[0].TotalProcessorTime.TotalMilliseconds - $idle) -lt 120) "$([math]::Round((Ours)[0].TotalProcessorTime.TotalMilliseconds - $idle)) ms of processor in 4 s"
Check 'files:title' ((Title-Of $window) -eq 'Photos') (Title-Of $window)
Close-All
Check 'files:gone-with-its-window' ((Ours).Count -eq 0) "$((Ours).Count) left"

# ---- ten thousand -------------------------------------------------------------------------------------------------
$clock.Restart()
Start-Process $filesExe -ArgumentList '--data-dir', "`"$data`"", "`"$many`"" | Out-Null
[void](Wait-Until { @(Our-Windows).Count -eq 1 } 20); Start-Sleep -Milliseconds 1500
$script:window = @(Our-Windows)[0]; Shot 'many'
$manyMemory = Memory
Check 'many:memory' ($manyMemory -lt 60) "$manyMemory MB with 10,000 files"
[void][Rmw.Hand]::ShowWindow($window, 6); Start-Sleep -Seconds 4; $low = Memory
[void][Rmw.Hand]::ShowWindow($window, 9); Start-Sleep -Seconds 2; Shot 'many-back'
Check 'many:gives-back-when-minimized' ($low -le $manyMemory) "$low MB in the taskbar, $(Memory) MB back from it"
$script:root = $UIA::FromHandle($window)
Check 'many:counted' (Wait-Until { Says '10000 items' } 8)
$drawn = (Files-Shown).Count
Check 'many:only-what-shows' ($drawn -gt 5 -and $drawn -lt 90) "$drawn of 10,000"
[void][Rmw.Hand]::SetForegroundWindow($window); Keys '{END}'
Check 'many:the-end' (Wait-Until { $null -ne (File-Item 'file 10000.txt') } 4); Shot 'many-end'
Keys '{HOME}'; Check 'many:the-start' (Wait-Until { $null -ne (File-Item 'file 1.txt') } 4)
Keys 'file 77'; Check 'many:typing-jumps' (Wait-Until { $null -ne (File-Item 'file 77.txt') } 4)
Close-All

# ---- names ------------------------------------------------------------------------------------------------------------
Open-Files $pics
Check 'files:lists-in-order' ((@(Files-Shown) | Where-Object { $_ -like 'photo*' } | Select-Object -First 3) -join '|' -eq 'photo 1.jpg|photo 2.jpg|photo 3.jpg') ((Files-Shown | Select-Object -First 8) -join '|')
Click-File 'budget.csv'
Check 'select:one' (Says '1 selected')
Keys '{F2}'; Shot 'rename'; Keys 'savings'; [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
# What is in front while Windows does it: nothing of its own may take the keys meant for the window.
$fronts = New-Object System.Collections.Generic.List[string]
function In-Front { $t = New-Object Text.StringBuilder 100; [void][Rmw.Hand]::GetClassNameW([Rmw.Hand]::GetForegroundWindow(), $t, 100); if (-not $fronts.Contains("$t")) { $fronts.Add("$t") } }
Check 'rename:done' (Wait-Until { In-Front; (Test-Path "$pics\savings.csv") -and -not (Test-Path "$pics\budget.csv") }) 'the extension stays'
Check 'rename:shows' (Wait-Until { In-Front; $null -ne (File-Item 'savings.csv') })
Keys '{F2}'; Shot 'rename-at-once'; Keys 'notes'; Keys '{ENTER}'
Check 'rename:again-at-once' (Wait-Until { In-Front; Test-Path "$pics\notes.csv" }) "$((Get-ChildItem $pics -Filter *.csv).Name -join ',')"
Check 'rename:nothing-comes-to-the-front' ($fronts.Count -eq 1 -and $fronts[0] -eq 'Window Class') ($fronts -join ', ')
Start-Sleep -Milliseconds 600
Keys '{F2}'; Keys '^a'; Keys 'notes.txt'; Keys '{ENTER}'; Shot 'rename-taken'
Check 'rename:taken-is-said' (Says 'already something with this name')
Keys '{ESC}'
Keys '^z'; Keys '^z'
Check 'rename:undone' (Wait-Until { Test-Path "$pics\budget.csv" }) ((Get-ChildItem $pics -Filter *.csv).Name -join ',')

# One after the other, as fast as each shows: the next name is not lost while Windows ends the one before.
Click-File 'budget.csv'
foreach ($name in 'one', 'two', 'three', 'four', 'five') { Keys "{F2}"; Keys $name; Keys '{ENTER}'; if (-not (Wait-Until { $null -ne (File-Item "$name.csv") } 5)) { break } }
Check 'rename:one-after-another' (Test-Path "$pics\five.csv") ((Get-ChildItem $pics -Filter *.csv).Name -join ',')
foreach ($n in 1..5) { Keys '^z'; Start-Sleep -Milliseconds 500 }
Check 'rename:all-undone' (Wait-Until { Test-Path "$pics\budget.csv" }) ((Get-ChildItem $pics -Filter *.csv).Name -join ',')

# ---- the bin, and back ----------------------------------------------------------------------------------------------------
Click-File 'notes.txt'; Keys '{DEL}'
Check 'delete:gone' (Wait-Until { -not (Test-Path "$pics\notes.txt") })
Start-Sleep -Milliseconds 500; Shot 'deleted'
Check 'delete:is-told' (Says 'In the Recycle Bin')
$recycled = (New-Object -ComObject Shell.Application).Namespace(10)
Check 'delete:is-in-the-bin' (@($recycled.Items() | Where-Object { $_.Name -like 'notes*' }).Count -ge 1)
Keys '^z'
Check 'delete:undone' (Wait-Until { (Test-Path "$pics\notes.txt") -and ([IO.File]::ReadAllText("$pics\notes.txt") -eq 'hello') } 10)
# For good only with Windows' own question.
function Question {
    foreach ($type in '#32770', 'OperationStatusWindow') {
        $h = [IntPtr]::Zero
        while (($h = [Rmw.Hand]::FindWindowExW([IntPtr]::Zero, $h, $type, [NullString]::Value)) -ne [IntPtr]::Zero) {
            $id = [uint32]0; [void][Rmw.Hand]::GetWindowThreadProcessId($h, [ref]$id)
            if ([Rmw.Hand]::IsWindowVisible($h) -and (Ours | Where-Object Id -eq $id)) { return $h }
        }
    }
    return $null
}
[void](Wait-Until { $null -ne (File-Item 'budget.csv') }); Click-File 'budget.csv'; Keys '+{DEL}'
$asked = Wait-Until { $null -ne (Question) } 6; Shot 'for-good'
Check 'delete:for-good-asks' $asked
Keys '{ESC}'; Start-Sleep -Milliseconds 700
Check 'delete:no-keeps-it' (Test-Path "$pics\budget.csv")
[void][Rmw.Hand]::SetForegroundWindow($window); Keys '+{DEL}'; [void](Wait-Until { $null -ne (Question) } 6); Keys '{ENTER}'
Check 'delete:yes-erases-it' (Wait-Until { -not (Test-Path "$pics\budget.csv") })

# ---- copying and moving ---------------------------------------------------------------------------------------------------------
[void][Rmw.Hand]::SetForegroundWindow($window)
Click-File 'notes.txt'; Keys '^c'
$list = [System.Windows.Forms.Clipboard]::GetFileDropList()
Check 'copy:others-see-it' ($list.Count -eq 1 -and $list[0] -eq "$pics\notes.txt") ($list -join ',')
Click-File 'Trip' -Twice
Check 'open:folder' (Wait-Until { (Title-Of $window) -eq 'Trip' }) (Title-Of $window)
Keys '^v'; Check 'paste:copied' (Wait-Until { (Test-Path "$trip\notes.txt") -and (Test-Path "$pics\notes.txt") })
Start-Sleep -Milliseconds 500; Keys '^v'
Check 'paste:taken-name-asks' (Wait-Until { $null -ne (Question) } 8); Shot 'pasted'
$ask = Question; if ($ask) { [void][Rmw.Hand]::PostMessageW($ask, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) }
Check 'paste:the-question-closes' (Wait-Until { $null -eq (Question) } 6)
[void][Rmw.Hand]::SetForegroundWindow($window); Click-File 'notes.txt'; Keys '^c'; Keys '^v'
Check 'paste:beside-itself' (Wait-Until { @(Get-ChildItem $trip -Filter '*.txt').Count -eq 2 } 8) ((Get-ChildItem $trip).Name -join ',')
Start-Sleep -Milliseconds 500; Keys '^z'; [void](Wait-Until { @(Get-ChildItem $trip -Filter '*.txt').Count -eq 1 } 8)
[void][Rmw.Hand]::SetForegroundWindow($window)
Click-File 'notes.txt'; Keys '^x'; Start-Sleep -Milliseconds 300; Shot 'cut'
Keys '%{LEFT}'; Check 'back' (Wait-Until { (Title-Of $window) -eq 'Photos' })
Click-File 'Empty' -Twice; [void](Wait-Until { (Title-Of $window) -eq 'Empty' }); Start-Sleep -Milliseconds 300; Shot 'empty'
Check 'empty:says-so' (Says 'This folder is empty')
Keys '^v'; Check 'paste:moved' (Wait-Until { (Test-Path "$empty\notes.txt") -and -not (Test-Path "$trip\notes.txt") })
Start-Sleep -Milliseconds 400; Keys '^z'; Check 'paste:move-undone' (Wait-Until { (Test-Path "$trip\notes.txt") -and -not (Test-Path "$empty\notes.txt") })
# Explorer's own copy, here; ours, in Explorer.
$shell = New-Object -ComObject Shell.Application
$shell.Namespace($pics).ParseName('photo 3.jpg').InvokeVerb('copy'); Start-Sleep -Milliseconds 800
[void][Rmw.Hand]::SetForegroundWindow($window); Keys '^v'
Check 'paste:from-explorer' (Wait-Until { Test-Path "$empty\photo 3.jpg" })
Click-File 'photo 3.jpg'; Keys '^x'; $shell.Namespace($trip).Self.InvokeVerb('paste')
Check 'cut:pasted-by-explorer' (Wait-Until { (Test-Path "$trip\photo 3.jpg") -and -not (Test-Path "$empty\photo 3.jpg") } 10)

# ---- a new folder, and a folder that changes by itself ------------------------------------------------------------------------------
[void][Rmw.Hand]::SetForegroundWindow($window); Keys '^+n'; Start-Sleep -Milliseconds 900; Shot 'new-folder'
Keys 'Plans'; Keys '{ENTER}'
Check 'folder:new-and-named' (Wait-Until { Test-Path "$empty\Plans" }) ((Get-ChildItem $empty).Name -join ',')
[IO.File]::WriteAllText("$empty\from outside.txt", 'x')
Check 'watch:shows-by-itself' (Wait-Until { $null -ne (File-Item 'from outside.txt') } 5)

# ---- searching ---------------------------------------------------------------------------------------------------------------------------
Keys '%{UP}'; [void](Wait-Until { (Title-Of $window) -eq 'Photos' }); Keys '^f'; Keys 'photo 1'
Check 'filter:as-it-is-typed' (Wait-Until { Says '13 found' } 4); Shot 'filter'
Keys '^a'; Keys 'treasure{ENTER}'
Check 'search:below' (Wait-Until { $null -ne (File-Item 'hidden treasure.txt') } 8); Shot 'search'
Keys '{ESC}'; Check 'search:left' (Wait-Until { $null -ne (File-Item 'photo 1.jpg') } 5)

# ---- the menu -----------------------------------------------------------------------------------------------------------------------------------
Click-File 'photo 2.jpg' -Right; Shot 'menu'
$row = Named 'Copy as path' $Kinds::ListItem
Check 'menu:opens' ($null -ne $row)
if ($row) { $at = Middle $row; Click-At $at[0] $at[1] }
Check 'menu:copies-the-path' ((Get-Clipboard) -eq "`"$pics\photo 2.jpg`"") (Get-Clipboard)
$spot = Clean-Spot; Click-File 'photo 2.jpg'; Keys '%{ENTER}'; $sheet = Wait-Until { $null -ne (Question) } 6; Shot 'properties'
Check 'properties:windows-own' $sheet
if ($sheet) { Keys '{ESC}' }

# ---- the band, and many at once ------------------------------------------------------------------------------------------------------------------
[void][Rmw.Hand]::SetForegroundWindow($window); Keys '{HOME}'; Start-Sleep -Milliseconds 300
$first = (File-Item 'Empty').Current.BoundingRectangle; $next = (File-Item 'photo 1.jpg').Current.BoundingRectangle
Drag ([int]($first.X - 6)) ([int]($first.Y + 20)) ([int]($next.X + $next.Width / 2)) ([int]($next.Y + $next.Height / 2)) 'band'
Check 'band:chooses' ((Says '3 selected') -or (Says '4 selected'))
Keys '^a'; Check 'select:all' (Says "$(@(Get-ChildItem $pics).Count) selected")
Click-File 'photo 1.jpg'; Key 0x10; Click-File 'photo 4.jpg'; Key 0x10 -Release
Check 'select:shift' (Says '4 selected')
Key 0x11; Click-File 'photo 2.jpg'; Key 0x11 -Release
Check 'select:control' (Says '3 selected'); Shot 'chosen'

# ---- dragging --------------------------------------------------------------------------------------------------------------------------------------------
$from = Middle (File-Item 'photo 5.jpg'); $to = Middle (File-Item 'Empty')
Drag $from[0] $from[1] $to[0] $to[1] 'drag'
Check 'drag:moves-into-a-folder' (Wait-Until { (Test-Path "$empty\photo 5.jpg") -and -not (Test-Path "$pics\photo 5.jpg") } 8)
Start-Sleep -Milliseconds 500
$from = Middle (File-Item 'photo 6.jpg'); $to = Middle (File-Item 'Empty'); Key 0x11
Drag $from[0] $from[1] $to[0] $to[1]; Key 0x11 -Release
Check 'drag:copies-with-ctrl' (Wait-Until { (Test-Path "$empty\photo 6.jpg") -and (Test-Path "$pics\photo 6.jpg") } 8)
# With an Explorer beside it.
Start-Process explorer.exe "`"$trip`""; Start-Sleep -Seconds 4
$theirs = $null; foreach ($w in $shell.Windows()) { if ($w.Document.Folder.Self.Path -eq $trip) { $theirs = [IntPtr]$w.HWND } }
if ($theirs) {
    $half = [int]($screen.Width / 2)
    [void][Rmw.Hand]::MoveWindow($window, 0, 0, $half, $screen.Height - 80, $true); [void][Rmw.Hand]::MoveWindow($theirs, $half, 0, $half, $screen.Height - 80, $true)
    Start-Sleep -Seconds 1; [void][Rmw.Hand]::SetForegroundWindow($window); Start-Sleep -Milliseconds 500
    $from = Middle (File-Item 'photo 7.jpg')
    Drag $from[0] $from[1] ([int]($half * 1.6)) ([int]($screen.Height * 0.75)) 'drag-to-explorer'
    Check 'drag:to-explorer' (Wait-Until { (Test-Path "$trip\photo 7.jpg") -and -not (Test-Path "$pics\photo 7.jpg") } 8)
    $their = Named 'photo 7.jpg' $null ($UIA::FromHandle($theirs))
    if ($their) {
        $from = Middle $their; $to = Middle (File-Item 'photo 8.jpg')
        Drag $from[0] $from[1] $to[0] $to[1] 'drag-from-explorer'
    }
    Check 'drag:from-explorer' (Wait-Until { (Test-Path "$pics\photo 7.jpg") -and -not (Test-Path "$trip\photo 7.jpg") } 8) "found there: $($null -ne $their)"
    [void][Rmw.Hand]::PostMessageW($theirs, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
}
else { Check 'drag:explorer-opened' $false }

# ---- list, a second window, a path that is none ----------------------------------------------------------------------------------------------------------
$list = Named 'As a list'; if ($list) { $at = Middle $list; Click-At $at[0] $at[1] }; Start-Sleep -Milliseconds 800; Shot 'list'
Check 'list:has-columns' ($null -ne (Named 'Size' $Kinds::Button))
$size = Named 'Size' $Kinds::Button; if ($size) { $at = Middle $size; Click-At $at[0] $at[1] }; Shot 'list-by-size'
Open-Files
Check 'second:same-process' ((Ours).Count -eq 1 -and @(Our-Windows).Count -eq 2) "$((Ours).Count) process, $(@(Our-Windows).Count) windows"
Start-Sleep -Seconds 2; Shot 'home'
Check 'home:places-and-disks' ((Says 'Downloads') -and (Says '(C:)'))
Open-Files '\\?\C:\Windows'
Check 'path:not-a-plain-one' (Says 'There is no folder at'); Shot 'not-a-path'
Close-All
Check 'close:all-of-them' ((Ours).Count -eq 0)
Open-Files $pics
$loop = [IntPtr]::Zero
while (($loop = [Rmw.Hand]::FindWindowExW([IntPtr]::Zero, $loop, 'Winit Thread Event Target', [NullString]::Value)) -ne [IntPtr]::Zero) {
    $id = [uint32]0; [void][Rmw.Hand]::GetWindowThreadProcessId($loop, [ref]$id)
    if (Ours | Where-Object Id -eq $id) { [void][Rmw.Hand]::PostMessageW($loop, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero); break }
}
Check 'close:however-it-is-asked' (Wait-Until { (Ours).Count -eq 0 } 8)
Close-All

# ---- the person's choice: our bar and our Start, and Win+E ---------------------------------------------------------------------------------------------------
# The ground of the window, where nothing else is drawn, beside the color a look asks for.
function Ground { # the last of our windows, at its bottom right corner
    $h = @(Our-Windows)[0]; if (-not $h) { return $null }
    $b = $UIA::FromHandle($h).Current.BoundingRectangle
    $dot = New-Object System.Drawing.Bitmap 1, 1; $g = [System.Drawing.Graphics]::FromImage($dot)
    $g.CopyFromScreen([int]($b.X + $b.Width - 30), [int]($b.Y + $b.Height - 14), 0, 0, $dot.Size); $g.Dispose()
    $c = $dot.GetPixel(0, 0); $dot.Dispose(); return $c
}
function Is-Color($Color, [int] $R, [int] $G, [int] $B) { $Color -and [math]::Abs($Color.R - $R) -le 5 -and [math]::Abs($Color.G - $G) -le 5 -and [math]::Abs($Color.B - $B) -le 5 }
function Write-Look([string] $Name, [string] $Mode, [string] $Base, [string] $Text) {
    $folder = Join-Path $Work $Name; New-Item -ItemType Directory -Force $folder | Out-Null
    [IO.File]::WriteAllText((Join-Path $folder 'rice.toml'), "schema = 1`n`n[meta]`nname = `"$Name`"`n`n[palette]`nbase = `"$Base`"`ntext = `"$Text`"`n`n[appearance]`nmode = `"$Mode`"`naccent = `"#B4637A`"`n", (New-Object Text.UTF8Encoding $false))
    return $folder
}
$honey = Write-Look 'honey' 'light' '#FFE9B0' '#3A2A10'; $deep = Write-Look 'deep' 'dark' '#0B2A3C' '#E0F0FF'
Remove-Item (Join-Path $data 'files.json') -Force -ErrorAction SilentlyContinue # no look known yet
$r = Invoke-Rmw @('apply', $honey, '--wait'); if ($r.code -ne 0) { Note 'apply-honey' $r.output }
Start-Process $filesExe -ArgumentList '--data-dir', "`"$data`"" | Out-Null
[void](Wait-Until { @(Our-Windows).Count -eq 1 } 15); Start-Sleep -Milliseconds 300
$first = Ground; Shot 'look-honey'
Check 'look:born-in-it' (Is-Color $first 255 233 176) "$first"
$r = Invoke-Rmw @('apply', $deep, '--wait'); if ($r.code -ne 0) { Note 'apply-deep' $r.output }
$script:window = @(Our-Windows)[0]; [void][Rmw.Hand]::SetForegroundWindow($script:window)
$follows = Wait-Until { Is-Color (Ground) 11 42 60 } 12; Shot 'look-deep'
Check 'look:follows-while-open' $follows "$(Ground)"
Close-All
Start-Process $filesExe -ArgumentList '--data-dir', "`"$data`"" | Out-Null
[void](Wait-Until { @(Our-Windows).Count -eq 1 } 15); Start-Sleep -Milliseconds 200
Check 'look:the-last-one-at-once' (Is-Color (Ground) 11 42 60) "$(Ground)"
Close-All

$rice = Join-Path $Work 'with-start'; New-Item -ItemType Directory -Force $rice | Out-Null
[IO.File]::WriteAllText((Join-Path $rice 'rice.toml'), "schema = 1`n`n[meta]`nname = `"With Start`"`n`n[start]`nmenu = `"ours`"`n`n[[bar]]`nposition = `"bottom`"`nthickness = 48`nleft = [`"start`"]`nright = [`"clock`"]`n", (New-Object Text.UTF8Encoding $false))
Write-Settings "[files]`nuse_ours = true`n"
$r = Invoke-Rmw @('apply', $rice, '--wait')
if ($r.code -ne 0) { Note 'apply' $r.output }
Start-Sleep -Seconds 5
Key 0x5B; Key 0x45; Key 0x45 -Release; Key 0x5B -Release
$opened = Wait-Until { @(Our-Windows).Count -eq 1 } 10; Start-Sleep -Seconds 1; Shot 'win-e'
Check 'choice:win-e-is-ours' $opened
$explorers = @($shell.Windows()).Count
Check 'choice:no-explorer-too' ($explorers -eq 0) "$explorers"
$r = Invoke-Rmw @('shutdown', '--wait')
Check 'shutdown:closes-the-window' (Wait-Until { (Ours).Count -eq 0 } 10) $r.output
Write-Settings "[files]`nuse_ours = false`n"
[void](Invoke-Rmw @('apply', $rice, '--wait')); Start-Sleep -Seconds 4
Key 0x5B; Key 0x45; Key 0x45 -Release; Key 0x5B -Release
Check 'choice:off-is-windows' ((Wait-Until { @($shell.Windows()).Count -gt $explorers } 10) -and (Ours).Count -eq 0)
foreach ($w in @($shell.Windows())) { $w.Quit() }

[void](Invoke-Rmw @('restore', '--original', '--wait'))
[void](Invoke-Rmw @('shutdown', '--wait'))
if (Test-Path (Join-Path $data 'logs')) { Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'logs') -Recurse -Force }

$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'files.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
