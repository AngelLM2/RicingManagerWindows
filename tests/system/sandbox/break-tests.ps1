<#
    v1.8 break-it suite (docs/16, "a campanha de quebra"): what an impatient or unlucky person does, and what
    a hostile file or a damaged disk does. Run ONLY inside Windows Sandbox (scripts\sandbox.ps1 -Suite break):
    it applies rices, damages Ricing Manager's own files, kills its processes and changes the time zone.

    Nothing here may crash a process of ours (an exit code above 4, or a core that has to be started again
    because it died), leave Windows half-changed, or leave the person without a taskbar.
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
$settings = Join-Path $data 'config\settings.toml'
$riceRoot = Join-Path $Bin 'extra-rices'

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type -Namespace Rmw -Name Win -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr FindWindowW(string cls, string title);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool IsWindowVisible(System.IntPtr window);
[System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SystemParametersInfoW(uint action, uint param, ref RECT value, uint winIni);
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool GetWindowRect(System.IntPtr window, ref RECT rect);
'@

# A process of ours, with a deadline: what it said, how it ended. An NTSTATUS (an access violation, a stack
# overflow, a fail-fast) is negative as an Int32; ours are 0..4.
function Run([string] $Exe, [string[]] $Arguments, [int] $Seconds = 60) {
    $stdout = Join-Path $env:TEMP "break-$([guid]::NewGuid()).out"
    $stderr = "$stdout.err"
    $quoted = @($Arguments | ForEach-Object { if ($_ -match '[\s"]' -or $_ -eq '') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } })
    $p = Start-Process $Exe -ArgumentList $quoted -NoNewWindow -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $null = $p.Handle # (Windows PowerShell keeps the exit code only for a process whose handle it read)
    $done = $p.WaitForExit($Seconds * 1000)
    if (-not $done) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    $text = ((Get-Content $stdout -Raw -Encoding UTF8 -ErrorAction SilentlyContinue) + (Get-Content $stderr -Raw -Encoding UTF8 -ErrorAction SilentlyContinue)).Trim()
    Remove-Item $stdout, $stderr -Force -ErrorAction SilentlyContinue
    [pscustomobject]@{ code = $(if ($done) { $p.ExitCode } else { -1 }); output = $text; timedOut = -not $done }
}
function Rmw([string[]] $Arguments, [int] $Seconds = 120) { Run $rmw ($Arguments + @('--data-dir', $data)) $Seconds }
function Crashed($Result) { $Result.timedOut -or $Result.code -lt 0 -or $Result.code -gt 4 }
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 100
    }
    return [bool](& $Condition)
}
# The core itself, not its apply helper (the same rmw-core.exe, started with --apply-helper).
function Core { Get-CimInstance Win32_Process -Filter "Name = 'rmw-core.exe'" -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -notmatch '--apply-helper' } | Select-Object -First 1 @{ n = 'Id'; e = { $_.ProcessId } } }
function Native-Visible { [Rmw.Win]::IsWindowVisible([Rmw.Win]::FindWindowW('Shell_TrayWnd', [NullString]::Value)) }
function Work-Area {
    $rect = New-Object Rmw.Win+RECT
    [void][Rmw.Win]::SystemParametersInfoW(0x30, 0, [ref]$rect, 0) # SPI_GETWORKAREA
    [System.Drawing.Rectangle]::FromLTRB($rect.Left, $rect.Top, $rect.Right, $rect.Bottom)
}
function Screen-Bounds { [System.Windows.Forms.Screen]::PrimaryScreen.Bounds }
function Write-Settings([string] $Text) {
    New-Item -ItemType Directory -Force (Split-Path $settings) | Out-Null
    [System.IO.File]::WriteAllText($settings, $Text)
}
function Write-Rice([string] $Folder, [string] $Body) {
    New-Item -ItemType Directory -Force $Folder | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $Folder 'rice.toml'), "schema = 1`n`n[meta]`nname = `"Break`"`n`n$Body")
}
# Lines a crash or a terminate leaves in our logs.
function Fatal-Lines([string] $DataDir = $data) {
    @(Get-ChildItem (Join-Path $DataDir 'logs') -Filter '*.log' -ErrorAction SilentlyContinue |
        ForEach-Object { Select-String -Path $_.FullName -Pattern 'fatal|terminate called|unhandled' -ErrorAction SilentlyContinue } |
        ForEach-Object { "$($_.Filename): $($_.Line)" })
}
function Step([string] $Name, [scriptblock] $Body) {
    try { & $Body }
    catch { Check "break:$Name-ran" $false "$($_.Exception.Message) at $($_.InvocationInfo.ScriptLineNumber)" }
}
$sakura = Join-Path $riceRoot 'Sakura Dawn'
$mocha = Join-Path $riceRoot 'Mocha Kawaii'
$tokyo = Join-Path $riceRoot 'Tokyo Midnight'
$diva = Join-Path $riceRoot 'Diva Stage'
Note 'rices' "$(@(Get-ChildItem $riceRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object Name) -join ', ')"
Note 'screen' "$(Screen-Bounds) work=$(Work-Area)"

# ---- 1. the owner's PC: an apostrophe in the profile (C:\Users\user'), accents in the paths --------------
Step 'odd-paths' {
    $oddRoot = Join-Path $Work ('Ricing Ma' + [char]0x00F1 + "ager's")
    $oddBin = Join-Path $oddRoot 'bin'
    New-Item -ItemType Directory -Force $oddRoot | Out-Null
    Copy-Item $Bin $oddBin -Recurse -Force
    $oddData = Join-Path $Work ('Jos' + [char]0x00E9 + "'s data")
    $oddRmw = Join-Path $oddBin 'rmw.exe'
    $r = Run $oddRmw @('apply', $sakura, '--wait', '--data-dir', $oddData) 180
    Check 'break:odd-paths-apply' ($r.code -eq 0) $r.output
    $bar = $null
    [void](Wait-Until { $script:bar = Get-Process rmw-bar -ErrorAction SilentlyContinue | Select-Object -First 1; $null -ne $script:bar } 15)
    Check 'break:odd-paths-bar-runs' ($null -ne $script:bar -and $script:bar.Path -like "$oddBin*") "bar: $(if ($script:bar) { $script:bar.Path })"
    $s = Run $oddRmw @('status', '--data-dir', $oddData)
    Check 'break:odd-paths-status' ($s.code -eq 0 -and $s.output -match 'Managed now:.*wallpaper') $s.output
    $r = Run $oddRmw @('restore', '--original', '--wait', '--data-dir', $oddData) 180
    Check 'break:odd-paths-restore' ($r.code -eq 0) $r.output
    [void](Run $oddRmw @('shutdown', '--wait', '--data-dir', $oddData))
    $fatal = Fatal-Lines $oddData
    Check 'break:odd-paths-no-fatal' ($fatal.Count -eq 0) ($fatal -join ' | ')
    Check 'break:odd-paths-taskbar-back' (Wait-Until { Native-Visible } 10) ''
}

# ---- 2. settings.toml damaged in every way: the core reads it, says what is wrong, keeps going ----------
Step 'settings-damaged' {
    $r = Rmw @('status')
    Check 'break:core-starts' ($r.code -eq 0) $r.output
    $nested = ('a = ' + ('[' * 5000) + (']' * 5000))
    $variants = [ordered]@{
        'empty'        = ''
        'garbage'      = -join ((1..2000) | ForEach-Object { [char](Get-Random -Minimum 1 -Maximum 0xD7FF) })
        'not-toml'     = "{ `"json`": true }"
        'nul-bytes'    = "schema = 1`n" + ([string][char]0 * 64)
        'deep'         = "schema = 1`n$nested"
        'huge'         = "schema = 1`n" + ('# ' + ('x' * 1022) + "`n") * 6000
        'wrong-types'  = "schema = `"one`"`n[core]`nkeep_in_tray = 7`n[tiling]`nenabled = `"yes`"`ngap = -40`nworkspaces = 99`n"
        'bad-hotkeys'  = "schema = 1`n[[hotkey]]`nkeys = `"Ctrl+Ctrl+Ctrl`"`naction = `"nothing.at.all`"`n[[hotkey]]`nkeys = `"`"`naction = `"rice.apply`"`npath = `"C:\\nowhere`"`n"
        'bad-rules'    = "schema = 1`n[[rule]]`nwhen = `"time`"`nat = `"25:99`"`naction = `"appearance.dark`"`n[[rule]]`nwhen = `"nonsense`"`n"
    }
    foreach ($name in $variants.Keys) {
        Write-Settings $variants[$name]
        $reload = Rmw @('settings', 'reload') 60
        $after = Rmw @('status') 60
        Check "break:settings-$name" (-not (Crashed $reload) -and $after.code -eq 0) "reload=$($reload.code): $(($reload.output -split "`n" | Select-Object -First 2) -join ' / ') status=$($after.code)"
    }
    # Read-only, then gone while the core runs.
    Write-Settings "schema = 1`n[core]`nkeep_in_tray = true`n"
    Set-ItemProperty $settings -Name IsReadOnly -Value $true
    $reload = Rmw @('settings', 'reload')
    Check 'break:settings-read-only' (-not (Crashed $reload)) "$($reload.code): $($reload.output)"
    Set-ItemProperty $settings -Name IsReadOnly -Value $false
    Remove-Item $settings -Force
    $reload = Rmw @('settings', 'reload')
    Check 'break:settings-gone' (-not (Crashed $reload) -and (Rmw @('status')).code -eq 0) "$($reload.code): $($reload.output)"
    $fatal = Fatal-Lines
    Check 'break:settings-no-fatal' ($fatal.Count -eq 0) ($fatal -join ' | ')
}

# ---- 3. apply after apply after apply, without waiting; a restore in the middle -----------------------------
Step 'rapid-fire' {
    # With the tray icon kept, the core stays between operations: another core now would be a crash.
    Write-Settings "schema = 1`n[core]`nkeep_in_tray = true`n"
    [void](Rmw @('settings', 'reload'))
    Start-Sleep -Seconds 1
    $coreBefore = Core
    $runs = foreach ($rice in @($sakura, $mocha, $diva, $sakura)) {
        $p = Start-Process $rmw -ArgumentList @('apply', "`"$rice`"", '--data-dir', "`"$data`"") -NoNewWindow -PassThru
        $null = $p.Handle
        $p
        Start-Sleep -Milliseconds 150
    }
    $restoring = Start-Process $rmw -ArgumentList @('restore', '--original', '--data-dir', "`"$data`"") -NoNewWindow -PassThru
    $null = $restoring.Handle
    $codes = @($runs + $restoring | ForEach-Object { [void]$_.WaitForExit(120000); $_.ExitCode })
    Check 'break:rapid-fire-no-crash' (@($codes | Where-Object { $_ -lt 0 -or $_ -gt 4 }).Count -eq 0) "exit codes: $($codes -join ', ') (3 = busy)"
    # Whatever got through, it settles: one state, the core the same, nothing fatal.
    Start-Sleep -Seconds 10
    $status = Rmw @('status')
    Check 'break:rapid-fire-core-survives' ($null -ne (Core) -and $null -ne $coreBefore -and (Core).Id -eq $coreBefore.Id) "core $($coreBefore.Id) -> $((Core).Id)"
    Check 'break:rapid-fire-status' ($status.code -eq 0) $status.output
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:rapid-fire-restores' ($r.code -eq 0) $r.output
    Check 'break:rapid-fire-taskbar-back' (Wait-Until { Native-Visible } 10) ''
}

# ---- 4. the applied rice's folder deleted; undo and restore still work (the store keeps copies) ------------
Step 'rice-deleted' {
    $copy = Join-Path $Work 'deleted-rice'
    Copy-Item $mocha $copy -Recurse -Force
    $r = Rmw @('apply', $copy, '--wait') 180
    Check 'break:deleted-rice-applied' ($r.code -eq 0) $r.output
    Remove-Item $copy -Recurse -Force
    Start-Sleep -Seconds 3 # the folder watch sees it go
    $undo = Rmw @('action', 'rice.undo') 180
    Check 'break:deleted-rice-undo' (-not (Crashed $undo)) "$($undo.code): $($undo.output)"
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:deleted-rice-restore' ($r.code -eq 0) $r.output
    Check 'break:deleted-rice-core-alive' ((Rmw @('status')).code -eq 0) ''
}

# ---- 5. the bar killed again and again: the supervisor gives up, Windows' taskbar is there, bar.on brings ours
Step 'bar-killed' {
    $r = Rmw @('apply', $sakura, '--wait') 180
    Check 'break:bar-rice' ($r.code -eq 0 -and (Wait-Until { $null -ne (Get-Process rmw-bar -ErrorAction SilentlyContinue) } 15)) $r.output
    foreach ($round in 1..6) {
        Get-Process rmw-bar -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 1500
    }
    Check 'break:bar-killed-taskbar-shows' (Wait-Until { Native-Visible } 10) "bar: $(@(Get-Process rmw-bar -ErrorAction SilentlyContinue).Count)"
    Check 'break:bar-killed-core-alive' ((Rmw @('status')).code -eq 0) ''
    Start-Sleep -Seconds 5
    $on = Rmw @('action', 'bar.on')
    Check 'break:bar-on-after-giving-up' (-not (Crashed $on) -and (Wait-Until { $null -ne (Get-Process rmw-bar -ErrorAction SilentlyContinue) } 15)) "$($on.code): $($on.output)"
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:bar-killed-restore' ($r.code -eq 0 -and (Wait-Until { Native-Visible } 10)) $r.output
}

# ---- 6. the command line, given nonsense -----------------------------------------------------------------------
Step 'cli' {
    $randomFile = Join-Path $Work 'random.rice'
    [System.IO.File]::WriteAllBytes($randomFile, [byte[]](1..4096 | ForEach-Object { Get-Random -Maximum 256 }))
    $emptyFile = Join-Path $Work 'empty.rice'
    [System.IO.File]::WriteAllBytes($emptyFile, [byte[]]@())
    $long = 'x' * 32000
    $weird = 'rice ' + [char]0x2728 + ' ' + [char]0x65E5 + [char]0x672C + " 'quoted' `"double`""
    $cases = @(
        @(), @('apply'), @('apply', ''), @('apply', 'C:\nowhere\at\all'), @('apply', $rmw), @('apply', $randomFile),
        @('apply', $long), @('apply', $weird), @('validate', $Work), @('restore'), @('restore', '--snapshot', '-1'),
        @('restore', '--snapshot', '99999999999999999999'), @('restore', '--snapshot', 'abc'), @('export', ''),
        @('export', 'C:\Windows\System32\nope'), @('pack', 'C:\nowhere'), @('import', $randomFile), @('import', $emptyFile),
        @('import', 'C:\nowhere.rice'), @('inspect', 'nonsense'), @('action', 'nonsense'), @('action', 'launch.app'),
        @('action', 'launch.app', '--app', $long), @('action', 'rice.apply', '--path', $randomFile), @('autostart', 'maybe'),
        @('plugin', 'install', $randomFile), @('plugin', 'install', 'C:\nowhere'), @('plugin', 'remove', '..\..\x'),
        @('plugin', 'approve', $weird), @('plugin', 'new', 'virus', (Join-Path $Work 'p')), @('settings'), @('settings', 'explode'),
        @('--version'), @('--help'), @('history', '--bogus'), @($long), @($weird), @('monitors'), @('apps')
    )
    $bad = @()
    foreach ($case in $cases) {
        $r = Rmw $case 90
        if (Crashed $r) { $bad += "[$(($case | ForEach-Object { if ($_.Length -gt 40) { $_.Substring(0, 40) + '...' } else { $_ } }) -join ' ')] -> $($r.code)" }
    }
    Check 'break:cli-never-crashes' ($bad.Count -eq 0) ($bad -join '; ')
    Check 'break:cli-core-alive' ((Rmw @('status')).code -eq 0) ''
    $fatal = Fatal-Lines
    Check 'break:cli-no-fatal' ($fatal.Count -eq 0) ($fatal -join ' | ')
}

# ---- 7. a wallpaper picture far larger than any screen; a picture that is not one ---------------------------
Step 'huge-picture' {
    $folder = Join-Path $Work 'huge-picture'
    New-Item -ItemType Directory -Force $folder | Out-Null
    $bitmap = New-Object System.Drawing.Bitmap 7000, 7000
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush((New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point 7000, 7000), [System.Drawing.Color]::DeepPink, [System.Drawing.Color]::Navy)
    $graphics.FillRectangle($brush, 0, 0, 7000, 7000)
    $bitmap.Save((Join-Path $folder 'huge.png'), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose(); $bitmap.Dispose(); $brush.Dispose()
    Write-Rice $folder "[wallpaper]`n`n[[wallpaper.monitor]]`nmatch = `"all`"`nkind = `"image`"`nsource = `"huge.png`"`nfit = `"fill`"`n"
    $r = Rmw @('apply', $folder, '--wait') 240
    Check 'break:huge-picture' (-not (Crashed $r)) "$($r.code): $($r.output)"
    $fake = Join-Path $Work 'fake-picture'
    New-Item -ItemType Directory -Force $fake | Out-Null
    Copy-Item $rmw (Join-Path $fake 'picture.png') # an executable named like a picture
    Write-Rice $fake "[wallpaper]`n`n[[wallpaper.monitor]]`nmatch = `"all`"`nkind = `"image`"`nsource = `"picture.png`"`n"
    $r = Rmw @('apply', $fake, '--wait') 120
    Check 'break:fake-picture-refused' ($r.code -ne 0 -and -not (Crashed $r)) "$($r.code): $($r.output)"
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:huge-picture-restore' ($r.code -eq 0) $r.output
}

# ---- 8. bars of absurd sizes: margins and a thickness larger than the screen ---------------------------------
Step 'absurd-bars' {
    $folder = Join-Path $Work 'absurd-bar'
    $screen = Screen-Bounds
    foreach ($bar in @(
            "[[bar]]`nposition = `"top`"`nthickness = 512`nmargin = [1024, 1024, 1024, 1024]`nmode = `"reserve`"`nleft = [`"start`", `"windows`"]`nright = [`"tray`", `"clock`"]`n",
            "[[bar]]`nposition = `"left`"`nthickness = 4`nradius = 1000`nlength = `"auto`"`ncenter = [`"clock`"]`n",
            "[[bar]]`nposition = `"bottom`"`nthickness = 40`nlength = 0`nleft = [`"clock`"]`n",
            "[[bar]]`nposition = `"right`"`nthickness = 300`nmode = `"reserve`"`ncenter = [`"windows`", `"tray`", `"media`", `"clock`"]`n")) {
        Write-Rice $folder $bar
        $r = Rmw @('apply', $folder, '--wait') 120
        Start-Sleep -Seconds 3
        # (Not $work: PowerShell names ignore case, and $Work is this script's folder.)
        $area = Work-Area
        # Refused (4, with the reason) or applied with at most half the screen for the bar (and Windows' own
        # taskbar strip, 48 px here, besides it).
        $sane = $r.code -eq 4 -or ($r.code -eq 0 -and $area.Width -ge $screen.Width / 2 - 2 -and $area.Height -ge $screen.Height / 2 - 60)
        Check "break:absurd-bar-$($results.Count)" (-not (Crashed $r) -and $sane -and ((Rmw @('status')).code -eq 0)) "apply=$($r.code) work=$area screen=${screen}: $(($bar -split "`n")[1..3] -join ' '); $(($r.output -split "`n" | Select-Object -Last 1))"
    }
    $r = Rmw @('restore', '--original', '--wait') 180
    $back = Wait-Until { $a = Work-Area; $a.Width -eq $screen.Width -and $a.Height -ge $screen.Height - 100 } 15
    Check 'break:absurd-bars-restore' ($r.code -eq 0 -and $back) "work=$(Work-Area) screen=$screen"
}

# ---- 9. a time zone change in the middle of a light/dark schedule: it follows at once ----------------------------
Step 'time-zone' {
    function Apps-Light { (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue).AppsUseLightTheme }
    $zoneBefore = (Get-TimeZone).Id
    Set-TimeZone -Id 'E. South America Standard Time' -ErrorAction SilentlyContinue # UTC-3, the owner's
    $now = Get-Date
    $folder = Join-Path $Work 'scheduled'
    Write-Rice $folder "[appearance]`nmode = `"schedule`"`n`n[appearance.schedule]`nlight_at = `"$($now.AddHours(-1).ToString('HH:mm'))`"`ndark_at = `"$($now.AddHours(3).ToString('HH:mm'))`"`n"
    $r = Rmw @('apply', $folder, '--wait') 120
    Check 'break:schedule-light-now' ($r.code -eq 0 -and (Apps-Light) -eq 1) "$($r.output) light=$(Apps-Light)"
    # Twelve hours later on the clock (Tokyo): past dark_at, before the next light_at.
    Set-TimeZone -Id 'Tokyo Standard Time'
    $dark = Wait-Until { (Apps-Light) -eq 0 } 90
    Check 'break:schedule-follows-a-new-time-zone' $dark "light=$(Apps-Light) now $(Get-Date -Format 'HH:mm') in $((Get-TimeZone).Id)"
    Set-TimeZone -Id $zoneBefore
    $r = Rmw @('restore', '--original', '--wait') 120
    Check 'break:schedule-restore' ($r.code -eq 0) $r.output
}

# ---- 10. the core killed in the middle of an apply: the next core finishes or undoes it, never half -------------
Step 'core-killed-mid-apply' {
    function Look {
        $p = Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue
        $d = Get-ItemProperty 'HKCU:\Control Panel\Desktop' -ErrorAction SilentlyContinue
        "apps=$($p.AppsUseLightTheme) system=$($p.SystemUsesLightTheme) wallpaper=$($d.WallPaper)"
    }
    $r = Rmw @('restore', '--original', '--wait') 180
    $before = Look
    $core = Core
    $apply = Start-Process $rmw -ArgumentList @('apply', "`"$tokyo`"", '--data-dir', "`"$data`"") -NoNewWindow -PassThru
    $null = $apply.Handle
    # The moment the apply helper is at work (the same rmw-core.exe, with --apply-helper).
    $midway = Wait-Until { $null -ne (Get-CimInstance Win32_Process -Filter "Name = 'rmw-core.exe'" | Where-Object { $_.CommandLine -match '--apply-helper' }) } 20
    if ($core) { Stop-Process -Id $core.Id -Force -ErrorAction SilentlyContinue }
    Note 'killed-mid-apply' "helper seen: $midway; core $($core.Id) killed"
    [void]$apply.WaitForExit(60000)
    Check 'break:killed-mid-apply-cli' ($apply.HasExited -and $apply.ExitCode -ge 0 -and $apply.ExitCode -le 4) "apply exit $($apply.ExitCode)"
    $status = Rmw @('status') 90
    Check 'break:killed-mid-apply-recovers' ($status.code -eq 0) $status.output
    # Whichever way it went, the person has a taskbar: ours (the rice went through) or Windows' (it was undone).
    $taskbar = Wait-Until { (Native-Visible) -or $null -ne (Get-Process rmw-bar -ErrorAction SilentlyContinue) } 15
    Check 'break:killed-mid-apply-taskbar' $taskbar "native=$(Native-Visible) bar=$(@(Get-Process rmw-bar -ErrorAction SilentlyContinue).Count)"
    $r = Rmw @('restore', '--original', '--wait') 180
    $after = Look
    Check 'break:killed-mid-apply-restore' ($r.code -eq 0 -and $after -eq $before -and (Wait-Until { Native-Visible } 10)) "before: $before; after: $after; $($r.output)"
}

# ---- 11. the data folder deleted with everything running: no spinning, the next operations still work -------------
Step 'data-gone' {
    $r = Rmw @('apply', $sakura, '--wait') 180
    Check 'break:data-gone-rice' ($r.code -eq 0) $r.output
    Start-Sleep -Seconds 2
    # What is open (state.db, the logs) stays; everything else goes: the store, the plans, settings.toml.
    Get-ChildItem $data -Force | Where-Object { $_.Name -ne 'logs' } | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
    Note 'data-gone-left' "$(@(Get-ChildItem $data -Recurse -File -Force -ErrorAction SilentlyContinue | ForEach-Object Name) -join ', ')"
    Start-Sleep -Seconds 3
    # A folder watch that lost its folder must not spin: under half a second of CPU in 4 s for each of ours.
    $first = @{}
    Get-Process rmw-* -ErrorAction SilentlyContinue | ForEach-Object { $first[$_.Id] = $_.TotalProcessorTime.TotalMilliseconds }
    Start-Sleep -Seconds 4
    $busy = @(Get-Process rmw-* -ErrorAction SilentlyContinue | Where-Object { $first.ContainsKey($_.Id) -and $_.TotalProcessorTime.TotalMilliseconds - $first[$_.Id] -gt 500 } | ForEach-Object { "$($_.Name) $([int]($_.TotalProcessorTime.TotalMilliseconds - $first[$_.Id])) ms" })
    Check 'break:data-gone-no-spin' ($busy.Count -eq 0) ($busy -join ', ')
    Check 'break:data-gone-core-alive' ((Rmw @('status')).code -eq 0) ''
    $r = Rmw @('apply', $mocha, '--wait') 180
    Check 'break:data-gone-apply' (-not (Crashed $r) -and $r.code -eq 0) "$($r.code): $($r.output)"
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:data-gone-restore' ($r.code -eq 0 -and (Wait-Until { Native-Visible } 10)) "$($r.code): $($r.output)"
}

# ---- 12. state.db damaged while the core is off: it starts, says so, and the next apply works -------------------
Step 'state-damaged' {
    [void](Rmw @('shutdown', '--wait'))
    $db = Join-Path $data 'state.db'
    $kept = Join-Path $Work 'state.db.kept'
    Copy-Item $db $kept -Force -ErrorAction SilentlyContinue
    [System.IO.File]::WriteAllBytes($db, [byte[]](1..512 | ForEach-Object { Get-Random -Maximum 256 }))
    $r = Rmw @('status') 60
    Check 'break:damaged-db-core-starts' ($r.code -eq 0) $r.output
    $r = Rmw @('apply', $sakura, '--wait') 180
    Check 'break:damaged-db-apply' ($r.code -eq 0) $r.output
    $r = Rmw @('restore', '--original', '--wait') 180
    Check 'break:damaged-db-restore' ($r.code -eq 0) $r.output
    Note 'damaged-db-files' "$(@(Get-ChildItem $data -Filter 'state*' | ForEach-Object Name) -join ', ')"
    [void](Rmw @('shutdown', '--wait'))
    [System.IO.File]::WriteAllBytes($db, [byte[]]@())
    $r = Rmw @('status') 60
    Check 'break:empty-db-core-starts' ($r.code -eq 0) $r.output
}

# ---- 13. the lifecycle (v1.8.1 review): stopping gives the screen back and starts nothing; a new start works at once
Step 'lifecycle' {
    function Log-Count([string] $Name, [string] $Text) {
        @(Select-String -Path (Join-Path $data "logs\$Name") -SimpleMatch -Pattern $Text -ErrorAction SilentlyContinue).Count
    }
    function Bar-Running { $null -ne (Get-Process rmw-bar -ErrorAction SilentlyContinue) }
    [void](Rmw @('restore', '--original', '--wait') 180)
    [void](Rmw @('shutdown', '--wait'))
    $areaBefore = Work-Area
    Note 'lifecycle-area' "$areaBefore"

    # (b) Nothing runs: `rmw shutdown --wait` and `rmw autostart` (the installer's and the uninstaller's) start
    # no core, no bar, no tiler (they did, only to end them).
    $seenFile = Join-Path $Work 'lifecycle-seen.txt'
    Remove-Item $seenFile, "$seenFile.stop" -Force -ErrorAction SilentlyContinue
    $watcher = Start-Job -ArgumentList $seenFile -ScriptBlock {
        param($file)
        Set-Content $file 'ready'
        $deadline = (Get-Date).AddSeconds(90)
        while ((Get-Date) -lt $deadline -and -not (Test-Path "$file.stop")) {
            Get-Process rmw-core, rmw-bar, rmw-tiler -ErrorAction SilentlyContinue | ForEach-Object { Add-Content $file $_.Name }
            Start-Sleep -Milliseconds 100
        }
    }
    $ready = Wait-Until { Test-Path $seenFile } 60
    $down = Rmw @('shutdown', '--wait') 60
    $auto = Rmw @('autostart', 'status') 30
    Start-Sleep -Milliseconds 500
    New-Item "$seenFile.stop" -ItemType File -Force | Out-Null
    [void](Wait-Job $watcher -Timeout 15)
    Remove-Job $watcher -Force -ErrorAction SilentlyContinue
    $seen = @(Get-Content $seenFile -ErrorAction SilentlyContinue | Where-Object { $_ -ne 'ready' } | Select-Object -Unique)
    Check 'break:lifecycle-shutdown-starts-nothing' ($ready -and $down.code -eq 0 -and $auto.code -eq 0 -and $seen.Count -eq 0) "watcher=$ready shutdown=$($down.code) '$($down.output)' autostart=$($auto.code) '$($auto.output)' seen: $($seen -join ', ')"

    # (a, d) A bar that reserves a strip; bar.off: it leaves by itself and the strip comes back. Sakura's bar
    # takes 44 px at the top (36 and its gap); Windows' taskbar stays auto-hidden (the rice's, undone by a restore), so the
    # strip is read at the top edge (the area before had Windows' taskbar at the bottom).
    function Top-Strip { (Work-Area).Top - (Screen-Bounds).Top }
    # The bar alone: the look's widgets, pet and island keep its program running, bar or not.
    foreach ($part in 'widgets', 'pet', 'island') { [void](Rmw @('part', $part, 'off', '--wait')) }
    $r = Rmw @('apply', $sakura, '--wait') 180
    $reserved = Wait-Until { (Bar-Running) -and (Top-Strip) -ge 30 } 15
    Check 'break:lifecycle-bar-reserves' ($r.code -eq 0 -and $reserved) "before=$areaBefore now=$(Work-Area): $($r.output)"
    $asked = Log-Count 'bar.log' 'bar: asked to leave'
    $stopped = Log-Count 'bar.log' 'bar: stopped'
    $left = Log-Count 'core.log' 'worker bar left'
    $off = Rmw @('action', 'bar.off')
    $back = Wait-Until { -not (Bar-Running) -and (Top-Strip) -le 2 } 15
    Check 'break:lifecycle-bar-off-gives-the-strip-back' ($off.code -eq 0 -and $back) "before=$areaBefore after=$(Work-Area) bar=$(Bar-Running): $($off.output)"
    $graceful = (Wait-Until { (Log-Count 'bar.log' 'bar: stopped') -gt $stopped } 10) -and (Log-Count 'bar.log' 'bar: asked to leave') -gt $asked -and (Log-Count 'core.log' 'worker bar left') -gt $left
    Check 'break:lifecycle-bar-off-leaves-gracefully' $graceful "asked $asked -> $(Log-Count 'bar.log' 'bar: asked to leave'), stopped $stopped -> $(Log-Count 'bar.log' 'bar: stopped'), core 'worker bar left' $left -> $(Log-Count 'core.log' 'worker bar left')"

    # (a, d) The same at exit: `rmw shutdown --wait` with the bar on.
    $on = Rmw @('action', 'bar.on')
    $reserved = Wait-Until { (Bar-Running) -and (Top-Strip) -ge 30 } 15
    Check 'break:lifecycle-bar-on-again' ($on.code -eq 0 -and $reserved) "now=$(Work-Area): $($on.output)"
    $stopped = Log-Count 'bar.log' 'bar: stopped'
    $left = Log-Count 'core.log' 'worker bar left'
    $notLeft = Log-Count 'core.log' 'worker bar did not leave by itself'
    $down = Rmw @('shutdown', '--wait') 90
    $back = Wait-Until { (Top-Strip) -le 2 } 10
    Check 'break:lifecycle-exit-gives-the-strip-back' ($down.code -eq 0 -and $back -and -not (Bar-Running)) "before=$areaBefore after=$(Work-Area) bar=$(Bar-Running): $($down.output)"
    $graceful = (Log-Count 'bar.log' 'bar: stopped') -gt $stopped -and (Log-Count 'core.log' 'worker bar left') -gt $left -and (Log-Count 'core.log' 'worker bar did not leave by itself') -eq $notLeft
    Check 'break:lifecycle-exit-bar-leaves-gracefully' $graceful "stopped $stopped -> $(Log-Count 'bar.log' 'bar: stopped'), left $left -> $(Log-Count 'core.log' 'worker bar left'), not left $notLeft -> $(Log-Count 'core.log' 'worker bar did not leave by itself')"
    Check 'break:lifecycle-exit-taskbar-back' (Wait-Until { Native-Visible } 10) ''

    # (c) Reopening at once: `rmw shutdown`, then a command right away (it waited 10-40 s, or said "busy").
    $r = Rmw @('status') 60
    $old = Core
    $down = Rmw @('shutdown')
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $again = Rmw @('status') 60
    $timer.Stop()
    $oldGone = $null -eq $old -or (Wait-Until { $null -eq (Get-Process -Id $old.Id -ErrorAction SilentlyContinue) } 15)
    $new = Core
    Check 'break:lifecycle-reopens-at-once' ($r.code -eq 0 -and $down.code -eq 0 -and $again.code -eq 0 -and $timer.Elapsed.TotalSeconds -lt 15 -and $oldGone -and $null -ne $new) "status=$($again.code) in $([Math]::Round($timer.Elapsed.TotalSeconds, 1)) s; core $($old.Id) -> $($new.Id): $($again.output)"
    foreach ($part in 'widgets', 'pet', 'island') { [void](Rmw @('part', $part, 'on', '--wait')) }
    [void](Rmw @('restore', '--original', '--wait') 180)
}

# ---- the end: nothing of ours left running, Windows' taskbar there, the logs kept --------------------------------
[void](Rmw @('shutdown', '--wait'))
Check 'break:taskbar-at-the-end' (Wait-Until { Native-Visible } 10) ''
$fatal = Fatal-Lines
Check 'break:no-fatal-at-all' ($fatal.Count -eq 0) ($fatal -join ' | ')
if (Test-Path (Join-Path $data 'logs')) {
    Remove-Item (Join-Path $Out 'break-logs') -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'break-logs') -Recurse -Force
}
$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'break.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
