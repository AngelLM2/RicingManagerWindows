<#
    Update system tests (ADR-0031). Run ONLY on a disposable Windows (Windows Sandbox, a throwaway machine): it
    installs, applies a rice, updates and uninstalls.

    Two setups made by scripts\package.ps1: this version and one with a higher version number. A small web server
    on this PC plays GitHub: it serves SHA256SUMS.txt and the higher version's setup, and writes down what it is
    asked for.

    What is checked: "off" asks nothing; a setup whose hash is wrong is thrown away; the newer version is seen,
    brought and checked by itself; "ask" does not install it; `rmw update install` does, and the bar and the core
    come back without the settings window; a setup changed on the disk is refused; one that waits goes on when
    the session starts; one that fails leaves the app running, and is not tried for ever.
#>
param(
    [Parameter(Mandatory)] [string] $Setup,
    [Parameter(Mandatory)] [string] $Newer,
    [Parameter(Mandatory)] [string] $Out,
    [int] $Port = 8731
)

$ErrorActionPreference = 'Continue'
$results = New-Object System.Collections.Generic.List[object]
function Check([string] $Name, $Condition, [string] $Detail = '') {
    $results.Add([pscustomobject]@{ name = $Name; ok = [bool]$Condition; detail = $Detail })
}
trap {
    $results.Add([pscustomobject]@{ name = 'script:error'; ok = $false; detail = ($_.Exception.ToString() + ' at ' + $_.InvocationInfo.PositionMessage) })
    continue
}

$app = Join-Path $env:LOCALAPPDATA 'Programs\Ricing Manager'
$data = Join-Path $env:LOCALAPPDATA 'RicingManagerWindows'
$updates = Join-Path $data 'updates'
$rmw = Join-Path $app 'rmw.exe'
$web = Join-Path $env:TEMP 'rmw-update-web'
$asked = Join-Path $env:TEMP 'rmw-update-asked.log'
$version = if ((Split-Path $Setup -Leaf) -match 'RicingManager-(\d+\.\d+\.\d+)-setup') { $Matches[1] } else { '?' }
$next = if ((Split-Path $Newer -Leaf) -match 'RicingManager-(\d+\.\d+\.\d+)-setup') { $Matches[1] } else { '?' }
Check 'update:two-versions' (($version -ne '?') -and ($next -ne '?') -and ([version]$next -gt [version]$version)) "$version, then $next"

function Invoke-Rmw([string[]] $Arguments) {
    $output = $null | & $rmw @Arguments 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 300
    }
    return [bool](& $Condition)
}
function Ours { @(Get-Process rmw-core, rmw-bar, rmw-wallpaper, rmw-plugin-host, rmw-settings, rmw-tiler -ErrorAction SilentlyContinue) }
# The core itself, not the children it runs from the same program (the apply helper, the update worker).
function Core-Ids {
    @(Get-CimInstance Win32_Process -Filter "Name = 'rmw-core.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -notmatch '--(apply-helper|update-worker|import-worker)' } | ForEach-Object ProcessId | Sort-Object)
}
function Installed-Version { (Get-Item (Join-Path $app 'rmw-core.exe') -ErrorAction SilentlyContinue).VersionInfo.ProductVersion }
function State { Get-Content (Join-Path $updates 'state.json') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json }
function Setups { @(Get-ChildItem $updates -Filter 'RicingManager-*' -ErrorAction SilentlyContinue) }
function Asked { @(Get-Content $asked -ErrorAction SilentlyContinue) }
function Core-Log([int] $Skip = 0) { @(Get-Content (Join-Path $data 'logs\core.log') -Encoding UTF8 -ErrorAction SilentlyContinue | Select-Object -Skip $Skip) }
function Install([string] $From, [string] $Log) {
    # Only setup itself: -Wait would also wait for the core an update starts again (it stays).
    $p = Start-Process $From -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=rices', "/LOG=`"$(Join-Path $Out $Log)`"" -PassThru
    if (-not $p.WaitForExit(300000)) { return -1 }
    return $p.ExitCode
}
function Set-Mode([string] $Mode) {
    New-Item -ItemType Directory -Force (Join-Path $data 'config') | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'config\settings.toml'), "schema = 1`n`n[updates]`nmode = `"$Mode`"`n")
}
# What the release is now: the setup under its name, and SHA256SUMS.txt (with another hash, when asked).
function Release([string] $File, [string] $Name, [string] $Hash = '') {
    Get-ChildItem $web -File | Remove-Item -Force
    Copy-Item $File (Join-Path $web $Name) -Force
    if (-not $Hash) { $Hash = (Get-FileHash -Algorithm SHA256 $File).Hash.ToLowerInvariant() }
    [IO.File]::WriteAllText((Join-Path $web 'SHA256SUMS.txt'), "$Hash  $Name`n")
    return $Hash
}

# ---- the web server: one request at a time, files of one folder, each request in a log ------------------------
New-Item -ItemType Directory -Force $web, $Out | Out-Null
if (Test-Path $asked) { Remove-Item $asked -Force }
$serverScript = Join-Path $env:TEMP 'rmw-update-server.ps1'
[IO.File]::WriteAllText($serverScript, @'
param([int] $Port, [string] $Root, [string] $Log)
$listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Loopback), $Port
$listener.Start()
while ($true) {
    $client = $listener.AcceptTcpClient()
    try {
        $client.ReceiveTimeout = 10000
        $stream = $client.GetStream()
        $reader = New-Object IO.StreamReader $stream, ([Text.Encoding]::ASCII)
        $first = $reader.ReadLine()
        while ($reader.ReadLine()) { }
        [IO.File]::AppendAllText($Log, "$first`n")
        $name = if ($first -match '^GET /([\w.\-]+) HTTP') { $Matches[1] } else { '' }
        $file = Join-Path $Root $name
        if ($name -and (Test-Path $file -PathType Leaf)) {
            $body = [IO.File]::OpenRead($file)
            $head = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 200 OK`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n")
            $stream.Write($head, 0, $head.Length)
            $body.CopyTo($stream)
            $body.Dispose()
        }
        else {
            $head = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 404 Not Found`r`nContent-Length: 0`r`nConnection: close`r`n`r`n")
            $stream.Write($head, 0, $head.Length)
        }
        $stream.Flush()
    }
    catch { }
    finally { $client.Close() }
}
'@)
$server = Start-Process powershell.exe -WindowStyle Hidden -PassThru -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$serverScript`"", '-Port', $Port, '-Root', "`"$web`"", '-Log', "`"$asked`""
$listening = Wait-Until { $c = New-Object Net.Sockets.TcpClient; try { $c.Connect('127.0.0.1', $Port); $true } catch { $false } finally { $c.Close() } } 20
Check 'update:server' $listening "port $Port"
Start-Sleep -Seconds 1
if (Test-Path $asked) { Remove-Item $asked -Force } # the look above
# What this script starts (rmw, and the core it starts) asks this server and not GitHub.
$env:RMW_UPDATE_SOURCE = "http://127.0.0.1:$Port/"

# ---- off asks nothing -------------------------------------------------------------------------------------------
$name = "RicingManager-$next-setup.exe"
[void](Release $Newer $name ('0' * 64))
Set-Mode 'off'
$code = Install $Setup 'update-setup-1.log'
Check 'update:installs' ($code -eq 0 -and (Installed-Version) -eq $version) "exit $code, $(Installed-Version)"
[void](Invoke-Rmw @('status'))
Start-Sleep -Seconds 20 # with this server, a core that may ask does so after 5 s
Check 'update:off-asks-nothing' ((Asked).Count -eq 0 -and (Core-Ids).Count -gt 0) ((Asked) -join ' | ')

# ---- a wrong hash (the person pressed the button: also while it is off) ----------------------------------------------
$r = Invoke-Rmw @('update')
Check 'update:wrong-hash-refused' ($r.code -ne 0 -and (Setups).Count -eq 0) "exit $($r.code): $($r.output); left: $((Setups | ForEach-Object Name) -join ', ')"
Check 'update:wrong-hash-was-downloaded' (@(Asked | Where-Object { $_ -match 'setup\.exe' }).Count -eq 1) ((Asked) -join ' | ')
[void](Invoke-Rmw @('update', 'install'))
Start-Sleep -Seconds 3
Check 'update:nothing-to-install' ((Installed-Version) -eq $version) (Installed-Version)

# ---- ask: seen, brought and checked by itself; not installed -----------------------------------------------------------
$hash = Release $Newer $name
$r = Invoke-Rmw @('apply', (Join-Path $data 'rices\Sakura Dawn'), '--wait')
Check 'update:rice-on' ($r.code -eq 0 -and (Wait-Until { Get-Process rmw-bar -ErrorAction SilentlyContinue } 20)) $r.output
[void](Invoke-Rmw @('shutdown', '--wait'))
Set-Mode 'ask'
[void](Invoke-Rmw @('status'))
$brought = Wait-Until { (State).version -eq $next } 90
$file = Join-Path $updates $name
Check 'update:brought-by-itself' ($brought -and (Test-Path $file) -and (Get-FileHash -Algorithm SHA256 $file).Hash -eq $hash) ((Setups | ForEach-Object Name) -join ', ')
Start-Sleep -Seconds 10
Check 'update:ask-does-not-install' ((Installed-Version) -eq $version -and -not (State).installing) (Installed-Version)
# It says so on the screen by itself, in a card that takes no focus (a moved mouse: somebody is there).
Add-Type -Namespace Rmw -Name Card -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)] static extern System.IntPtr FindWindowExW(System.IntPtr parent, System.IntPtr after, string name, string title);
[System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool IsWindowVisible(System.IntPtr window);
[System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool GetWindowRect(System.IntPtr window, int[] rect);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern void mouse_event(uint what, int x, int y, uint data, System.UIntPtr extra);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
public static int[] Where() { System.IntPtr w = System.IntPtr.Zero; while ((w = FindWindowExW(System.IntPtr.Zero, w, "RicingManagerWindows.Notice", null)) != System.IntPtr.Zero) { if (IsWindowVisible(w)) { int[] r = new int[4]; GetWindowRect(w, r); return r; } } return null; }
'@
function Card-Shows { [Rmw.Card]::mouse_event(1, 3, 0, 0, [UIntPtr]::Zero); [Rmw.Card]::mouse_event(1, -3, 0, 0, [UIntPtr]::Zero); $null -ne [Rmw.Card]::Where() }
Check 'update:says-so-on-the-screen' (Wait-Until { Card-Shows } 30) "$([Rmw.Card]::Where() -join ',')"
Start-Sleep -Milliseconds 800
if (Get-Command Screen-Shot -ErrorAction SilentlyContinue) { Screen-Shot 'update-card' }
$card = [Rmw.Card]::Where()
if ($card) {
    Add-Type -AssemblyName System.Drawing, System.Windows.Forms
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $shot = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
    $paint = [System.Drawing.Graphics]::FromImage($shot); $paint.CopyFromScreen(0, 0, 0, 0, $shot.Size); $paint.Dispose()
    $shot.Save((Join-Path $Out 'update-card.png')); $shot.Dispose()
    # "Later": it goes, and the version waits. (Inside of the window's shadow: 384 logical pixels of card.)
    $edge = [int]((($card[2] - $card[0]) - 384) / 2)
    [void][Rmw.Card]::SetCursorPos($card[0] + $edge + 200, $card[3] - $edge - 38); Start-Sleep -Milliseconds 300
    [Rmw.Card]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60; [Rmw.Card]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
    Check 'update:later-takes-it-away' (Wait-Until { $null -eq [Rmw.Card]::Where() } 8) ''
    Start-Sleep -Seconds 4
    Check 'update:and-it-stays-away' (-not (Card-Shows) -and (State).version -eq $next -and (State).toldAt -gt 0) "$((State) | ConvertTo-Json -Compress)"
}

# ---- the person installs it: everything comes back, without the settings window ----------------------------------------
# It does not start with Windows here: only the setup's /RELAUNCH brings the core back.
$before = Core-Ids
$r = Invoke-Rmw @('update', 'install')
Check 'update:install-starts' ($r.code -eq 0) $r.output
$new = Wait-Until { (Installed-Version) -eq $next -and @(Core-Ids | Where-Object { $before -notcontains $_ }).Count -gt 0 } 180
Check 'update:core-comes-back' $new "version $(Installed-Version), core $((Core-Ids) -join ',') (before: $($before -join ','))"
Check 'update:bar-comes-back' (Wait-Until { Get-Process rmw-bar -ErrorAction SilentlyContinue } 40) ((Ours | ForEach-Object Name) -join ', ')
Check 'update:no-settings-window' (-not (Get-Process rmw-settings -ErrorAction SilentlyContinue)) ''
Check 'update:settled' (Wait-Until { $s = State; $s -and -not $s.installing -and -not $s.version -and $s.failures -eq 0 } 20) (State | ConvertTo-Json -Compress)
Check 'update:says-so-once' (@(Core-Log | Where-Object { $_ -match "this is version $([regex]::Escape($next)), which came by itself" }).Count -eq 1) ''
[void](Wait-Until { -not (Get-Process 'RicingManager-*' -ErrorAction SilentlyContinue) } 30)
$r = Invoke-Rmw @('update')
Check 'update:newest-now' ($r.code -eq 0 -and $r.output -match 'newest' -and (Setups).Count -eq 0) "$($r.output); left: $((Setups | ForEach-Object Name) -join ', ')"

# ---- a setup changed after it was checked ---------------------------------------------------------------------------------
[void](Invoke-Rmw @('shutdown', '--wait'))
$code = Install $Setup 'update-setup-2.log'
Set-Mode 'auto'
$r = Invoke-Rmw @('update')
Check 'update:ready-again' ($code -eq 0 -and $r.output -match [regex]::Escape($next)) $r.output
if (Test-Path $file) { [IO.File]::AppendAllText($file, 'x') }
$before = Core-Ids
[void](Invoke-Rmw @('update', 'install'))
Check 'update:changed-setup-refused' ((Wait-Until { (State).failures -eq 1 } 30) -and (Installed-Version) -eq $version -and ((Core-Ids) -join ',') -eq ($before -join ',')) "$(Installed-Version); $(State | ConvertTo-Json -Compress)"

# ---- one that waits goes on when the session starts ---------------------------------------------------------------------------
[void](Invoke-Rmw @('shutdown', '--wait'))
Remove-Item $updates -Recurse -Force -ErrorAction SilentlyContinue
$r = Invoke-Rmw @('update')
[void](Invoke-Rmw @('shutdown', '--wait'))
Check 'update:waits-for-the-session' ((State).version -eq $next -and (Installed-Version) -eq $version) $r.output
Start-Process (Join-Path $app 'rmw-core.exe') -ArgumentList '--startup' -WindowStyle Hidden
Check 'update:installs-at-sign-in' (Wait-Until { (Installed-Version) -eq $next } 180) (Installed-Version)
Check 'update:back-after-sign-in' (Wait-Until { (Core-Ids).Count -gt 0 -and (Get-Process rmw-bar -ErrorAction SilentlyContinue) -and -not (State).installing } 60) ((Ours | ForEach-Object Name) -join ', ')

# ---- a setup that fails: the app stays, and it is not tried for ever -----------------------------------------------------------
[void](Wait-Until { -not (Get-Process 'RicingManager-*' -ErrorAction SilentlyContinue) } 30)
[void](Release (Join-Path $env:WINDIR 'System32\whoami.exe') 'RicingManager-99.0.0-setup.exe') # ends with 1: it knows no /VERYSILENT
$r = Invoke-Rmw @('update')
$before = Core-Ids
[void](Invoke-Rmw @('update', 'install'))
Check 'update:failed-setup-noted' (Wait-Until { (State).failures -eq 1 -and -not (State).installing } 30) (State | ConvertTo-Json -Compress)
Check 'update:failed-setup-leaves-the-app' (((Core-Ids) -join ',') -eq ($before -join ',') -and (Installed-Version) -eq $next) "$(Installed-Version)"
# (A moment later it looks again by itself: busy meanwhile, so it is asked until it takes it.)
[void](Wait-Until { if ((State).failures -lt 2) { [void](Invoke-Rmw @('update', 'install')); Start-Sleep -Seconds 2 }; (State).failures -eq 2 } 60)
[void](Invoke-Rmw @('shutdown', '--wait'))
$lines = (Core-Log).Count
Start-Process (Join-Path $app 'rmw-core.exe') -ArgumentList '--startup' -WindowStyle Hidden
Start-Sleep -Seconds 15
$tried = @(Core-Log $lines | Where-Object { $_ -match 'installing version' })
Check 'update:given-up-after-two' ((State).failures -eq 2 -and (State).version -eq '99.0.0' -and $tried.Count -eq 0 -and (Core-Ids).Count -gt 0) "$(State | ConvertTo-Json -Compress); $($tried -join ' | ')"

# ---- the end ----------------------------------------------------------------------------------------------------------------
$entry = Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}_is1' -ErrorAction SilentlyContinue
if (Test-Path (Join-Path $data 'logs')) { Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'update-logs') -Recurse -Force }
if (Test-Path (Join-Path $updates 'setup.log')) { Copy-Item (Join-Path $updates 'setup.log') (Join-Path $Out 'update-last-setup.log') -Force }
if ($entry) {
    $p = Start-Process $entry.UninstallString.Trim('"') -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/RESTORE=1', '/KEEPDATA=0' -PassThru
    [void]$p.WaitForExit(60000)
    Check 'update:uninstalls' (Wait-Until { -not (Test-Path (Join-Path $app 'rmw-core.exe')) -and (Ours).Count -eq 0 } 180) ((Ours | ForEach-Object Name) -join ', ')
}
if ($server -and -not $server.HasExited) { $server.Kill() }
$env:RMW_UPDATE_SOURCE = $null

$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'update.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
