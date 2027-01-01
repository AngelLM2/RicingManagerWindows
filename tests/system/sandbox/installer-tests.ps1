<#
    M8 system tests (the installer). Run ONLY inside Windows Sandbox (run-in-sandbox.ps1 -Suite
    installer): it installs, applies rices and uninstalls.

    Acceptance of v1.0 (docs/04 M8): installs and uninstalls without admin (everything per user:
    files under %LOCALAPPDATA%, the uninstall entry in HKCU); the official rices land in the
    library, validate and apply in under 3 s; installing over it stops and restarts the core;
    uninstalling offers to restore the original Windows and always gives Windows' taskbar back,
    removes the start-with-Windows entry, and keeps or removes the data as asked.
#>
param(
    [Parameter(Mandatory)] [string] $Setup,
    [Parameter(Mandatory)] [string] $Out,
    # An older setup: installed and running first, this one installed over it (the owner's path).
    [string] $Older = ''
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

Add-Type -Namespace Rmw -Name Win -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr FindWindowEx(System.IntPtr parent, System.IntPtr after, string className, string title);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsWindowVisible(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern uint GetWindowThreadProcessId(System.IntPtr window, out uint pid);
'@
Add-Type -AssemblyName System.Windows.Forms, System.Drawing

$app = Join-Path $env:LOCALAPPDATA 'Programs\Ricing Manager'
$data = Join-Path $env:LOCALAPPDATA 'RicingManagerWindows'
$rmw = Join-Path $app 'rmw.exe'
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}_is1'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$official = 'Aero Morning', 'Moonlit Lake', 'Neon Rain', 'First Snow', 'Summer Hill', 'Last Train', 'Quiet Wood', 'Diva Stage', 'Tokyo Midnight', 'Sakura Dawn', 'Mocha Kawaii', 'Blink', 'Fjord Frost', 'Matcha Garden', 'Ember Pulse', 'Lilac Paper', 'Your Rice'

function Invoke-Rmw([string[]] $Arguments) {
    $output = $null | & $rmw @Arguments 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 200
    }
    return [bool](& $Condition)
}
function Ours { @(Get-Process rmw-core, rmw-bar, rmw-wallpaper, rmw-plugin-host, rmw-settings, rmw-files, rmw-tiler -ErrorAction SilentlyContinue) }
# Windows' own taskbar: Explorer's Shell_TrayWnd (the bar has a window of that class too, for the tray).
function Taskbar-Visible {
    $explorer = @(Get-Process explorer -ErrorAction SilentlyContinue | ForEach-Object Id)
    $window = [IntPtr]::Zero
    while (($window = [Rmw.Win]::FindWindowEx([IntPtr]::Zero, $window, 'Shell_TrayWnd', $null)) -ne [IntPtr]::Zero) {
        $owner = [uint32]0
        [void][Rmw.Win]::GetWindowThreadProcessId($window, [ref]$owner)
        if ($explorer -contains $owner) { return [Rmw.Win]::IsWindowVisible($window) }
    }
    return $false
}
function Light { (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue).AppsUseLightTheme }
function Shot([string] $Name) {
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bitmap = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
    $g = [System.Drawing.Graphics]::FromImage($bitmap)
    $g.CopyFromScreen($bounds.Location, [System.Drawing.Point]::Empty, $bounds.Size)
    $bitmap.Save((Join-Path $Out "installer-$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bitmap.Dispose()
}
function Install([string] $Log, [string] $From = $Setup) {
    $started = Get-Date
    # Only setup itself: -Wait would also wait for the core an update starts again (it stays).
    $p = Start-Process $From -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=rices', "/LOG=`"$(Join-Path $Out $Log)`"" -PassThru
    if (-not $p.WaitForExit(300000)) { return [pscustomobject]@{ code = -1; seconds = 300 } }
    return [pscustomobject]@{ code = $p.ExitCode; seconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 1) }
}
# Whatever setup complained of. Silent, it answers its own message boxes and goes on, and exits with 0 (v3.2.0 stopped
# with an internal error for everybody who opened it, and every test of it passed).
function Complaints([string] $Log) {
    $text = Get-Content (Join-Path $Out $Log) -Raw -ErrorAction SilentlyContinue
    if (-not $text) { return 'no log' }
    return (([regex]::Matches($text, '(?s)(Exception message|Message box \([^)]*\)):.{0,400}') |
            Where-Object { $_.Value -notmatch 'Exit Setup\?' } | # the robot's own Enter on "Cancel", answered No
            Select-Object -First 1 | ForEach-Object Value) -replace '\s+', ' ')
}
# As a person does: opened, its license accepted, Next, Next, Install, Finish.
function Install-ByHand([string] $Log, [string] $From = $Setup) {
    $keys = New-Object -ComObject WScript.Shell
    $p = Start-Process $From -ArgumentList "/LOG=`"$(Join-Path $Out $Log)`"" -PassThru
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    while (-not $p.HasExited -and $clock.Elapsed.TotalSeconds -lt 120) {
        Start-Sleep -Milliseconds 900
        if ((Complaints $Log) -match 'Exception') { break }
        foreach ($one in Get-Process 'RicingManager-*' -ErrorAction SilentlyContinue) { if ($one.MainWindowHandle -ne 0) { [void]$keys.AppActivate($one.Id) } }
        Start-Sleep -Milliseconds 200
        $keys.SendKeys('%a'); Start-Sleep -Milliseconds 120; $keys.SendKeys('{ENTER}')
    }
    $done = $p.HasExited
    Get-Process 'RicingManager-*' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    return [pscustomobject]@{ done = $done; seconds = [math]::Round($clock.Elapsed.TotalSeconds, 1) }
}
# The uninstaller copies itself to %TEMP% and runs from there: wait for the programs to go.
function Uninstall([string[]] $Answers, [string] $Log) {
    # The one Windows has for it (Settings > Apps): a setup that ran while an older uninstaller was still leaving
    # names its own unins001.exe.
    $entry = Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}_is1' -ErrorAction SilentlyContinue
    $uninstaller = if ($entry) { $entry.UninstallString.Trim('"') } else { Join-Path $app 'unins000.exe' }
    if (-not (Test-Path $uninstaller)) { return $false }
    $arguments = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$(Join-Path $Out $Log)`"") + $Answers
    $p = Start-Process $uninstaller -ArgumentList $arguments -PassThru
    [void]$p.WaitForExit(60000)
    return Wait-Until { -not (Test-Path (Join-Path $app 'rmw-core.exe')) -and -not (Get-Process '_iu*' -ErrorAction SilentlyContinue) } 180
}
# What of ours still runs, and how it was started (for a failure's detail).
function Ours-Detail {
    (Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object { $_.Name -like 'rmw*' -or $_.Name -like '_iu*' } |
        ForEach-Object { "$($_.ProcessId) $($_.CommandLine) (parent $($_.ParentProcessId))" }) -join ' | '
}

# Every program installed is this setup's version (v1.8.0 shipped the settings window and the bar of v1.7,
# left in the build folder by an older build: every window closed itself at once).
$version = if ((Split-Path $Setup -Leaf) -match 'RicingManager-(\d+\.\d+\.\d+)-setup') { $Matches[1] } else { '?' }
function Wrong-Versions {
    @('rmw-core.exe', 'rmw.exe', 'rmw-settings.exe', 'rmw-files.exe', 'rmw-bar.exe', 'rmw-plugin-host.exe', 'rmw-wallpaper.exe', 'rmw-tiler.exe', 'rmw-elevated.exe') |
        ForEach-Object { $stamped = (Get-Item (Join-Path $app $_) -ErrorAction SilentlyContinue).VersionInfo.ProductVersion; if ($stamped -ne $version) { "$_ $stamped" } }
}
# The settings window opens, finds the core and stays (a window that shows and closes 0.2 s later passed before).
function Settings-Stays([string] $Name) {
    $log = Join-Path $data 'logs\settings.log'
    $skip = @(Get-Content $log -Encoding UTF8 -ErrorAction SilentlyContinue).Count
    $window = Start-Process (Join-Path $app 'rmw-settings.exe') -PassThru
    $shown = Wait-Until { $window.Refresh(); $window.MainWindowHandle -ne [IntPtr]::Zero } 20
    $connected = Wait-Until { @(Get-Content $log -Encoding UTF8 -ErrorAction SilentlyContinue | Select-Object -Skip $skip | Where-Object { $_ -match 'connected to the core' }).Count -gt 0 } 20
    Start-Sleep -Seconds 5
    $open = -not $window.HasExited
    $lines = @(Get-Content $log -Encoding UTF8 -ErrorAction SilentlyContinue | Select-Object -Skip $skip | ForEach-Object { ($_ -split ' INFO  | WARN  ')[-1] })
    Check "installer:$Name" ($shown -and $connected -and $open) "shown=$shown connected=$connected open-after-5s=$open; $(($lines | Select-Object -Last 5) -join ' | ')"
    if (-not $window.HasExited) { [void]$window.CloseMainWindow(); [void](Wait-Until { $window.HasExited } 10) }
}
function Leftovers { @('CMakeFiles', 'cmake_install.cmake' | Where-Object { Test-Path (Join-Path $data "rices\$_") }) }

$lightBefore = Light
Note 'setup' "$(Split-Path $Setup -Leaf), $([math]::Round((Get-Item $Setup).Length / 1MB, 1)) MB$(if ($Older) { "; over $(Split-Path $Older -Leaf)" })"

# ---- the owner's path: an older version installed and running, this one over it --------------------------------
if ($Older) {
    $r = Install 'setup-older.log' $Older
    Check 'installer:older-installs' ($r.code -eq 0) "exit $($r.code)"
    [void](Invoke-Rmw @('apply', (Join-Path $data 'rices\Sakura Dawn'), '--wait'))
    $oldWindow = Start-Process (Join-Path $app 'rmw-settings.exe') -PassThru
    [void](Wait-Until { $oldWindow.Refresh(); $oldWindow.MainWindowHandle -ne [IntPtr]::Zero } 20)
    Start-Sleep -Seconds 3
    $r = Install 'setup-over-older.log'
    Check 'installer:updates-over-older' ($r.code -eq 0 -and $r.seconds -lt 20) "exit $($r.code) in $($r.seconds) s"
    $wrong = @(Wrong-Versions)
    Check 'installer:every-program-new-over-older' ($wrong.Count -eq 0) "expected $version; $($wrong -join ', ')"
    Settings-Stays 'settings-stays-over-older'
    Check 'installer:older-leftovers-removed' ((Leftovers).Count -eq 0) ((Leftovers) -join ', ')
    $gone = Uninstall @('/RESTORE=1', '/KEEPDATA=0') 'uninstall-older.log'
    Check 'installer:uninstalls-over-older' ($gone -and (Wait-Until { (Ours).Count -eq 0 } 20)) (Ours-Detail)
    [void](Wait-Until { Taskbar-Visible } 10)
}

# ---- opened by hand, as most people install it ------------------------------------------------------------------------
$r = Install-ByHand 'setup-by-hand.log'
$said = Complaints 'setup-by-hand.log'
Check 'installer:installs-by-hand' ($r.done -and -not $said -and @(Wrong-Versions).Count -eq 0) "finished=$($r.done) in $($r.seconds) s; $said"
Start-Sleep -Seconds 4
Get-Process rmw-settings -ErrorAction SilentlyContinue | Stop-Process -Force
[void](Uninstall @('/RESTORE=1', '/KEEPDATA=0') 'uninstall-by-hand.log')
[void](Wait-Until { (Ours).Count -eq 0 } 20)

# ---- install ---------------------------------------------------------------------------------------------
$r = Install 'setup-1.log'
Check 'installer:installs' ($r.code -eq 0) "exit $($r.code) in $($r.seconds) s"
$said = Complaints 'setup-1.log'
Check 'installer:says-nothing-is-wrong' (-not $said) "$said"
$programs = 'rmw-core.exe', 'rmw.exe', 'rmw-settings.exe', 'rmw-files.exe', 'rmw-bar.exe', 'rmw-plugin-host.exe', 'rmw-wallpaper.exe', 'rmw-tiler.exe', 'rmw-elevated.exe', 'slint_cpp.dll', 'vcruntime140.dll'
$missing = @($programs | Where-Object { -not (Test-Path (Join-Path $app $_)) })
Check 'installer:programs-per-user' ($missing.Count -eq 0) ("in $app" + $(if ($missing) { '; missing ' + ($missing -join ', ') } else { '' }))
$wrong = @(Wrong-Versions)
Check 'installer:every-program-this-version' ($wrong.Count -eq 0) "expected $version; $($wrong -join ', ')"
Check 'installer:no-build-leftovers-in-rices' ((Leftovers).Count -eq 0) ((Leftovers) -join ', ')
Check 'installer:uninstall-entry-in-hkcu' (Test-Path $uninstallKey) ''
$hklm = Test-Path 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}_is1'
Check 'installer:nothing-machine-wide' (-not $hklm) ''
Check 'installer:start-menu' (Test-Path (Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\Ricing Manager.lnk')) ''
Check 'installer:examples-and-docs' ((Test-Path (Join-Path $app 'plugins\examples\clock\plugin.toml')) -and (Test-Path (Join-Path $app 'docs\user-guide.md'))) ''
$present = @($official | Where-Object { Test-Path (Join-Path $data "rices\$_\rice.toml") })
Check 'installer:official-rices-in-library' ($present.Count -eq $official.Count) ($present -join ', ')

# ---- the official rices --------------------------------------------------------------------------------------
foreach ($rice in $official) {
    $r = Invoke-Rmw @('validate', (Join-Path $data "rices\$rice"))
    Check "installer:valid-$($rice.ToLower().Replace(' ', '-'))" ($r.code -eq 0) $r.output
}
$times = @()
foreach ($rice in 'Aero Morning', 'Moonlit Lake', 'Neon Rain', 'First Snow', 'Summer Hill', 'Last Train', 'Quiet Wood', 'Sakura Dawn', 'Mocha Kawaii', 'Tokyo Midnight', 'Diva Stage', 'Blink', 'Fjord Frost', 'Matcha Garden', 'Ember Pulse', 'Lilac Paper') {
    $started = Get-Date
    $r = Invoke-Rmw @('apply', (Join-Path $data "rices\$rice"), '--wait')
    $ms = [int]((Get-Date) - $started).TotalMilliseconds
    $times += "$rice $ms ms"
    Check "installer:applies-$($rice.ToLower().Replace(' ', '-'))" ($r.code -eq 0) "$ms ms; $($r.output)"
    if ($rice -eq 'Ember Pulse') { Check 'installer:video-wallpaper-starts' (Wait-Until { Get-Process rmw-wallpaper -ErrorAction SilentlyContinue } 15) '' } # its wallpaper moves
    Start-Sleep -Seconds 3
    Shot ($rice.ToLower().Replace(' ', '-'))
}
Note 'apply-times' ($times -join '; ')
# 4 s since v1.7 (it was 3): a theme apply waits ~1.6 s to put back what Explorer writes late into the pointers and
# the recent colors (ADR-0022, the restore that is 100%); measured 2.1-2.5 s, a run's slowest up to ~3.4 s.
# 5 s since v3.0, which draws the pointers and has widgets, a pet and an island: on GitHub's Windows 10 machines it takes
# 3.4 s where v2.0 took 4.5 s, the slowest up to 4.8 s from here (the look itself is on the screen after 1 to 2 s).
$slow = @($times | Where-Object { [int](($_ -split ' ')[-2]) -ge 5000 })
# Which part of it took so long, as the core has it.
$parts = @(Get-Content (Join-Path $data 'logs\core.log') -ErrorAction SilentlyContinue | Where-Object { $_ -match 'apply: (\d+) ms \(read' -and [int]$Matches[1] -ge 4500 } | ForEach-Object { ($_ -split 'apply: ')[-1] })
# One of the fifteen may meet a disk that is busy with something else (seen on GitHub's machines: 3 s to write the history,
# with the look already on the screen); two are ours.
$worst = @($times | ForEach-Object { [int](($_ -split ' ')[-2]) } | Sort-Object | Select-Object -Last 1)[0]
Check 'installer:apply-under-5s' ($slow.Count -le 1 -and $worst -lt 10000) "$($times -join '; ') $($parts -join ' | ')"
Check 'installer:bar-replaces-taskbar' ((Wait-Until { (Get-Process rmw-bar -ErrorAction SilentlyContinue) -and -not (Taskbar-Visible) } 15)) ''

# The window opens from where it was installed, and stays.
Settings-Stays 'settings-opens-and-stays'

# ---- start with Windows, then install over it ---------------------------------------------------------------------
$r = Invoke-Rmw @('autostart', 'on')
$entry = (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).RicingManagerWindows
Check 'installer:autostart-entry' ($r.code -eq 0 -and $entry -like "*$app\rmw-core.exe*--startup*") "$entry"
$coreBefore = @(Get-Process rmw-core -ErrorAction SilentlyContinue | ForEach-Object Id)
$r = Install 'setup-2.log'
Check 'installer:updates-in-place' ($r.code -eq 0) "exit $($r.code) in $($r.seconds) s"
$restarted = Wait-Until { @(Get-Process rmw-core -ErrorAction SilentlyContinue | Where-Object { $coreBefore -notcontains $_.Id }).Count -gt 0 } 30
Check 'installer:update-restarts-the-core' $restarted "before: $($coreBefore -join ',')"
Check 'installer:update-keeps-the-rice' ((Wait-Until { Get-Process rmw-bar -ErrorAction SilentlyContinue } 20)) ''
Settings-Stays 'settings-stays-after-update'

# Everything stops with the settings window open: its process too, at once (until v3.2 each update waited half a
# minute for it).
$openWindow = Start-Process (Join-Path $app 'rmw-settings.exe') -PassThru
[void](Wait-Until { $openWindow.Refresh(); $openWindow.MainWindowHandle -ne [IntPtr]::Zero } 20)
Start-Sleep -Seconds 3
$clock = [System.Diagnostics.Stopwatch]::StartNew()
$r = Invoke-Rmw @('shutdown', '--wait')
Check 'installer:everything-stops-with-its-window-open' ($r.code -eq 0 -and $openWindow.HasExited -and $clock.Elapsed.TotalSeconds -lt 15) ('exit {0} in {1:N1} s' -f $r.code, $clock.Elapsed.TotalSeconds)

# ---- uninstall: restore, remove everything ---------------------------------------------------------------------------
# With the settings window open, as on the owner's PC (v1.6: it started the core again right after the uninstaller
# stopped it, and the data folder lost its store but kept state.db).
$openWindow = Start-Process (Join-Path $app 'rmw-settings.exe') -PassThru
[void](Wait-Until { $openWindow.Refresh(); $openWindow.MainWindowHandle -ne [IntPtr]::Zero } 20)
Start-Sleep -Seconds 3
$gone = Uninstall @('/RESTORE=1', '/KEEPDATA=0') 'uninstall-1.log'
Check 'installer:uninstalls' $gone (Ours-Detail)
Check 'installer:processes-gone' ((Wait-Until { (Ours).Count -eq 0 } 20)) ((Ours | ForEach-Object Name) -join ', ')
Check 'installer:taskbar-back' ((Wait-Until { Taskbar-Visible } 10)) ''
Check 'installer:original-look-back' ((Light) -eq $lightBefore) "AppsUseLightTheme $lightBefore -> $(Light)"
Check 'installer:autostart-removed' ($null -eq (Get-ItemProperty $runKey -ErrorAction SilentlyContinue).RicingManagerWindows) ''
Check 'installer:entry-removed' (-not (Test-Path $uninstallKey)) ''
Check 'installer:data-removed-when-asked' (-not (Test-Path $data)) ''
Check 'installer:settings-closed-with-it' $openWindow.HasExited ''
# Windows never points into a store that is gone (the wallpaper, the cursors, the sounds come back by the user's path).
$intoStore = @(& reg.exe query HKCU /s /f 'RicingManagerWindows\store' /d 2>$null | Where-Object { $_ -match 'RicingManagerWindows\\store' })
Check 'installer:nothing-points-into-the-store' ($intoStore.Count -eq 0) (($intoStore | Select-Object -First 8) -join ' | ')
Shot 'after-uninstall'

# ---- again, keeping the data ------------------------------------------------------------------------------------------
$r = Install 'setup-3.log'
Check 'installer:reinstalls' ($r.code -eq 0) "exit $($r.code)"
$r = Invoke-Rmw @('apply', (Join-Path $data 'rices\Sakura Dawn'), '--wait')
$gone = Uninstall @('/RESTORE=0') 'uninstall-2.log'
Check 'installer:uninstalls-again' $gone (Ours-Detail)
Check 'installer:data-kept-by-default' (Test-Path (Join-Path $data 'rices\Sakura Dawn\rice.toml')) ''
Check 'installer:taskbar-back-without-restore' ((Wait-Until { Taskbar-Visible } 10)) ''
Check 'installer:processes-gone-again' ((Wait-Until { (Ours).Count -eq 0 } 20)) ((Ours | ForEach-Object Name) -join ', ')

if (Test-Path (Join-Path $data 'logs')) { Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'logs') -Recurse -Force }
$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'installer.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
