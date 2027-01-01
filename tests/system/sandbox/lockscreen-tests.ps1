<#
    The widgets drawn into the lock screen's picture (ADR-0032). Run ONLY inside Windows Sandbox
    (run-in-sandbox.ps1 -Suite lockscreen): it changes the real (sandboxed) lock screen picture.

    A rice with lock screen widgets: Windows' lock screen picture becomes the one with them, as large as
    the screen; the part switched off, an undo and a restore each bring the person's own back. The picture
    goes to the output folder (lockscreen-drawn.jpg) for a visual check.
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

$rmw = Join-Path $Bin 'rmw.exe'
$data = Join-Path $Work 'data'
$store = Join-Path $data 'store'

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type -Namespace Rmw -Name Dpi -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool SetProcessDPIAware();
'@
[void][Rmw.Dpi]::SetProcessDPIAware()
$null = [Windows.System.UserProfile.LockScreen, Windows.System.UserProfile, ContentType = WindowsRuntime]
$delivery = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\ContentDeliveryManager'

function Invoke-Rmw([string[]] $Arguments) {
    $output = & $rmw @Arguments --data-dir $data 2>&1 | Out-String
    return [pscustomobject]@{ code = $LASTEXITCODE; output = $output.Trim() }
}
function Wait-Until([scriptblock] $Condition, [double] $Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { return $true }
        Start-Sleep -Milliseconds 250
    }
    return [bool](& $Condition)
}
function Lock-Image { "$([Windows.System.UserProfile.LockScreen]::OriginalImageFile.LocalPath)" }
function Spotlight { "$((Get-ItemProperty $delivery -ErrorAction SilentlyContinue).RotatingLockScreenEnabled)" }
# The picture rmw-bar drew last is the one Windows names: the same bytes, in the store.
function Drawn-Is-On {
    $image = Lock-Image
    $file = Join-Path $data 'bar\lockscreen.jpg'
    if ($image -notlike '*\store\*.jpg' -or -not (Test-Path $file) -or -not (Test-Path $image)) { return $false }
    (Get-FileHash $image).Hash -eq (Get-FileHash $file).Hash
}
function New-Picture([string] $Path, [System.Drawing.Color] $Color) {
    New-Item -ItemType Directory -Force (Split-Path $Path) | Out-Null
    $bitmap = New-Object System.Drawing.Bitmap 1600, 900
    $paint = [System.Drawing.Graphics]::FromImage($bitmap)
    $paint.Clear($Color)
    $paint.Dispose()
    $bitmap.Save($Path, [System.Drawing.Imaging.ImageFormat]::Jpeg)
    $bitmap.Dispose()
}
function New-Rice([string] $Name, [string] $LockScreen) {
    $folder = Join-Path $Work $Name
    New-Item -ItemType Directory -Force $folder | Out-Null
    "schema = 1`n`n[meta]`nname = `"$Name`"`n`n$LockScreen`n" | Out-File (Join-Path $folder 'rice.toml') -Encoding ascii
    $folder
}

# A picture of the person's own first, set the way our app sets one: a rice with an image, applied from another
# data folder and left there.
$own = New-Rice 'own' "[lockscreen]`nimage = `"assets/own.jpg`""
New-Picture (Join-Path $own 'assets\own.jpg') ([System.Drawing.Color]::FromArgb(255, 30, 90, 140))
$otherData = Join-Path $Work 'other-data'
$r = & $rmw apply $own --wait --data-dir $otherData 2>&1 | Out-String
Check 'own-picture' ($LASTEXITCODE -eq 0) $r.Trim()
& $rmw shutdown --wait --data-dir $otherData *> $null
$before = Lock-Image
$beforeSpotlight = Spotlight
Check 'own-picture-on' ($before -like '*other-data*') $before

# ---- 1. widgets over the person's own picture ----------------------------------------------------------------
# (No weather: the Sandbox has no network. No photos either: they are left out, and the others show.)
$widgets = New-Rice 'widgets' "[lockscreen]`nwidgets = [`"calendar`", `"moon`", `"countdown`", `"photos`"]`nside = `"right`""
$r = Invoke-Rmw @('apply', $widgets, '--wait')
Check 'apply' ($r.code -eq 0) $r.output
$on = Wait-Until { Drawn-Is-On } 90
$drawn = Lock-Image
Check 'drawn-picture-on' $on "image=$drawn"
if ($on) {
    Copy-Item $drawn (Join-Path $Out 'lockscreen-drawn.jpg') -Force
    $picture = [System.Drawing.Image]::FromFile($drawn)
    $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    Check 'as-large-as-the-screen' ($picture.Width -eq $bounds.Width -and $picture.Height -eq $bounds.Height) "$($picture.Width)x$($picture.Height) on $($bounds.Width)x$($bounds.Height)"
    # The widgets are on the right; the left is the person's picture, as it was.
    $bitmap = New-Object System.Drawing.Bitmap $picture
    $picture.Dispose()
    $colors = { param($x) @(for ($y = 0; $y -lt $bitmap.Height; $y += 6) { $bitmap.GetPixel($x, $y).ToArgb() }) | Sort-Object -Unique }
    $left = @(& $colors ([int]($bitmap.Width * 0.12))).Count
    $right = @(& $colors ([int]($bitmap.Width * 0.88))).Count
    Check 'widgets-on-their-side' ($right -gt 3 -and $left -le 3) "shades: left $left, right $right"
    $bitmap.Dispose()
}
$r = Invoke-Rmw @('inspect', 'lockscreen')
Check 'ours' ($r.output -match '"picture"') $r.output

# One of them put on the other side: it is there, and only it.
"schema = 1`n`n[meta]`nname = `"widgets`"`n`n[lockscreen]`nwidgets = [`"calendar`", `"moon`", `"countdown`", `"photos`"]`nside = `"right`"`nplaces = { moon = [0.12, 0.5] }`n" | Out-File (Join-Path $widgets 'rice.toml') -Encoding ascii
$r = Invoke-Rmw @('apply', $widgets, '--wait')
Check 'placed:apply' ($r.code -eq 0) $r.output
$on = Wait-Until { (Lock-Image) -ne $drawn -and (Drawn-Is-On) } 90
$drawn = Lock-Image
Check 'placed:drawn-again' $on "image=$drawn"
if ($on) {
    Copy-Item $drawn (Join-Path $Out 'lockscreen-placed.jpg') -Force
    $picture = [System.Drawing.Image]::FromFile($drawn)
    $bitmap = New-Object System.Drawing.Bitmap $picture
    $picture.Dispose()
    $left = @(& $colors ([int]($bitmap.Width * 0.12))).Count
    $right = @(& $colors ([int]($bitmap.Width * 0.88))).Count
    Check 'placed:where-it-was-put' ($right -gt 3 -and $left -gt 3) "shades: left $left, right $right"
    $bitmap.Dispose()
}

# ---- 2. drawn once, it is left alone ---------------------------------------------------------------------
Start-Sleep -Seconds 10
Check 'stays' ((Lock-Image) -eq $drawn) (Lock-Image)
$files = @(Get-ChildItem $store -File -Filter '*.jpg' -ErrorAction SilentlyContinue).Count
Check 'store-stays-small' ($files -le 3) "$files pictures"

# ---- 3. the part switched off, and on again --------------------------------------------------------------
$r = Invoke-Rmw @('part', 'lockscreen', 'off', '--wait')
Check 'part-off' ($r.code -eq 0) $r.output
Check 'part-off:own-picture-back' (Wait-Until { (Lock-Image) -eq $before } 10) (Lock-Image)
Start-Sleep -Seconds 8
Check 'part-off:stays-back' ((Lock-Image) -eq $before) (Lock-Image)
$r = Invoke-Rmw @('part', 'lockscreen', 'on', '--wait')
Check 'part-on' ($r.code -eq 0) $r.output
Check 'part-on:drawn-again' (Wait-Until { Drawn-Is-On } 90) (Lock-Image)

# ---- 4. the same rice without them ---------------------------------------------------------------------------
"schema = 1`n`n[meta]`nname = `"widgets`"`n`n[lockscreen]`ntips = false`n" | Out-File (Join-Path $widgets 'rice.toml') -Encoding ascii
$r = Invoke-Rmw @('apply', $widgets, '--wait')
Check 'without-them' ($r.code -eq 0) $r.output
Check 'without-them:own-picture-back' (Wait-Until { (Lock-Image) -eq $before } 10) (Lock-Image)
# Undone: they are there again.
$r = Invoke-Rmw @('action', 'rice.undo')
Check 'undo' ($r.code -eq 0) $r.output
Check 'undo:drawn-again' (Wait-Until { Drawn-Is-On } 90) (Lock-Image)

# ---- 5. the original Windows ------------------------------------------------------------------------------
$r = Invoke-Rmw @('restore', '--original', '--wait')
Check 'restore' ($r.code -eq 0) $r.output
Check 'restore:own-picture-back' (Wait-Until { (Lock-Image) -eq $before } 10) (Lock-Image)
Check 'restore:spotlight-as-before' ((Spotlight) -eq $beforeSpotlight) "$(Spotlight) (before: $beforeSpotlight)"
Check 'restore:no-bar-left' (Wait-Until { -not (Get-Process rmw-bar -ErrorAction SilentlyContinue) } 15) ''
Start-Sleep -Seconds 8
Check 'restore:stays-back' ((Lock-Image) -eq $before) (Lock-Image)

& $rmw shutdown --wait --data-dir $data *> $null
if (Test-Path (Join-Path $data 'logs')) { Copy-Item (Join-Path $data 'logs') (Join-Path $Out 'logs-lockscreen') -Recurse -Force }

# ---- report -----------------------------------------------------------------------------------------
$results | ConvertTo-Json -Depth 4 | Out-File (Join-Path $Out 'lockscreen.json') -Encoding utf8
$results | ForEach-Object { '{0} {1} {2}' -f ($(if ($_.ok) { 'PASS' } else { 'FAIL' })), $_.name, $_.detail }
if (@($results | Where-Object { -not $_.ok }).Count -gt 0) { exit 1 }
exit 0
