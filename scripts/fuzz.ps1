<#
.SYNOPSIS
    Builds the libFuzzer targets (fuzz/, docs/history/06 §4) and runs each for a while, seeded from the
    repository's own files (rices, plugins, widgets) and Windows' own cursors.
.DESCRIPTION
    Corpora grow in build\fuzz\corpus\<target> (kept between runs); a crash, leak or timeout lands
    in build\fuzz\crashes\<target> and fails the run. Reproduce one with
    build\fuzz\bin\fuzz_<target>.exe <file>.
.EXAMPLE
    .\scripts\fuzz.ps1                                  # every target, 60 s each (the CI smoke)
    .\scripts\fuzz.ps1 -Target rice_toml -Seconds 3600  # one target, an hour
#>
[CmdletBinding()]
param(
    [string[]] $Target = @(),
    [int] $Seconds = 60,
    [switch] $NoBuild
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$root = $script:RepoRoot
$work = Join-Path $root 'build\fuzz'
$bin = Join-Path $work 'bin'

if (-not $NoBuild) {
    Push-Location $root
    try {
        cmake --preset fuzz | Out-Null
        if ($LASTEXITCODE -ne 0) { throw 'Configure failed (preset fuzz).' }
        cmake --build --preset fuzz
        if ($LASTEXITCODE -ne 0) { throw 'Build failed (preset fuzz).' }
    }
    finally {
        Pop-Location
    }
}

$all = Get-ChildItem $bin -Filter 'fuzz_*.exe' | ForEach-Object { $_.BaseName.Substring(5) } | Sort-Object
if ($Target.Count -gt 0) { $all = $all | Where-Object { $_ -in $Target } }
if (-not $all) { throw 'No fuzz targets to run.' }

$utf8 = New-Object Text.UTF8Encoding $false
function Seed([string] $Name, [string] $File, [byte[]] $Bytes) {
    $dir = Join-Path $work "corpus\$Name"
    New-Item -ItemType Directory -Force $dir | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $dir $File), $Bytes)
}
function Seed-Text([string] $Name, [string] $File, [string] $Text, [int] $Prefix = -1) {
    [byte[]] $bytes = $utf8.GetBytes($Text)
    if ($Prefix -ge 0) { $bytes = [byte[]]@($Prefix) + $bytes }
    Seed $Name $File $bytes
}
function Seed-Files([string] $Name, [string] $Pattern, [int] $Prefix = -1) {
    $i = 0
    foreach ($file in Get-ChildItem $root -Recurse -File -Filter $Pattern -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -notmatch '\\build\\|\\\.git\\' }) {
        [byte[]] $bytes = [IO.File]::ReadAllBytes($file.FullName)
        if ($Prefix -ge 0) { $bytes = [byte[]]@($Prefix) + $bytes }
        Seed $Name ("repo-{0}-{1}" -f $i++, $file.Name) $bytes
    }
}

# ---- seeds: what the parsers really read --------------------------------------------------------
Seed-Files 'rice_toml' 'rice.toml'
Seed-Files 'plugin_toml' 'plugin.toml'
Seed-Files 'widget_slint' '*.slint'
Seed-Text 'settings_toml' 'seed.toml' @'
[core]
keep_in_tray = true

[[hotkey]]
keys = "Win+Alt+D"
action = "appearance.toggle"

[[rule]]
when = "time"
at = "19:00"
action = "rice.apply"
rice = 'C:\Rices\night'

[tiling]
enabled = true
mode = "mac"

[tiling.keys]
workspace = "Alt+Win+#"

[[tiling.rule]]
app = "Spotify.exe"
do = "workspace"
workspace = 3
'@
$cursors = Join-Path $env:WINDIR 'Cursors'
$i = 0
foreach ($file in Get-ChildItem $cursors -File -Include '*.cur', '*.ani' -Recurse -ErrorAction SilentlyContinue | Select-Object -First 40) {
    $prefix = if ($file.Extension -eq '.ani') { 1 } else { 0 }
    Seed 'cursor_file' ("win-{0}-{1}" -f $i++, $file.Name) ([byte[]]@($prefix) + [IO.File]::ReadAllBytes($file.FullName))
}
$i = 0
foreach ($file in Get-ChildItem (Join-Path $env:WINDIR 'Media') -Filter '*.wav' -ErrorAction SilentlyContinue | Sort-Object Length | Select-Object -First 12) {
    Seed 'sound_file' ("win-{0}.wav" -f $i++) ([IO.File]::ReadAllBytes($file.FullName))
}
Seed-Text 'cursor_inf' 'seed.inf' @'
[Version]
signature="$CHICAGO$"

[DefaultInstall]
AddReg = Scheme.Reg

[Scheme.Reg]
HKCU,"Control Panel\Cursors\Schemes","%SCHEME_NAME%",,"%10%\%CUR_DIR%\%pointer%,%10%\%CUR_DIR%\%help%,%10%\%CUR_DIR%\%work%"

[Strings]
CUR_DIR = "Cursors\Neon"
SCHEME_NAME = "Neon"
pointer = "normal.cur"
help = "help.cur"
work = "working.ani"
'@
Seed-Text 'tweaks' 'seed.txt' "Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`nTaskbarAl`nsome text"
Seed-Text 'url' 'seed.txt' "https://api.open-meteo.com/v1/forecast?latitude=-23.5&longitude=-46.6`nAccept: application/json"
Seed-Text 'bridge' 'hello.json' '{"type":"hello","version":1,"plugins":[{"id":"io.github.x.y","instance":1}]}'
Seed-Text 'bridge' 'set.json' '{"type":"set","instance":3,"property":"title","value":"Song"}'
Seed-Text 'plans' 'video.json' '{"version":1,"entries":[{"monitor":"primary","file":"C:\\v\\a.mp4","fit":"fill"},{"monitor":"all","file":"","fit":"fill"}],"policy":{"pauseOnFullscreen":true,"pauseOnBattery":true,"pauseWhenCovered":true,"fpsLimit":30,"mute":true}}' 2
Seed-Text 'plans' 'live.json' '{"version":2,"background":"#101020","entries":[{"monitor":"all","source":"image","file":"C:\\s\\a.png","fit":"tile","effects":{"brightness":0.1,"contrast":1.2,"saturation":0.5,"hue":30,"speed":1,"blur":4,"parallax":0.5,"zoom":0.3,"vignette":0.4},"particles":[{"kind":"snow","color":"#ffffff","count":50,"size":1,"speed":1,"direction":90,"glow":false},{"kind":"fireflies","count":20}]}],"policy":{"fps_limit":30}}' 2
Seed-Text 'steam_vdf' 'libraryfolders.vdf' "`"libraryfolders`"`n{`n`t`"0`"`n`t{`n`t`t`"path`"`t`t`"C:\\Program Files (x86)\\Steam`"`n`t}`n`t`"1`"`n`t{`n`t`t`"path`"`t`t`"D:\\SteamLibrary`"`n`t}`n}"
Seed-Text 'tiling' 'plan.json' '{"version":1,"mode":"linux","layout":"master-stack","workspaces":9,"gap":8,"outerGap":8,"masterSize":55,"border":true,"borderColor":"#89B4FA","runAsAdmin":false,"keys":[{"command":"focus_left","modifiers":3,"key":37,"anyDigit":false},{"command":"workspace","modifiers":10,"key":0,"anyDigit":true}],"rules":[{"app":"Calculator.exe","class":"","title":"","do":"float","workspace":1}]}' 0
Seed-Text 'tiling' 'windows.json' '{"version":1,"windows":[{"window":1311234,"process":4242,"rect":[-1900,10,-100,900],"maximized":false,"hidden":true,"placed":true}]}' 1
Seed-Text 'tiling' 'model.bin' 'add add go send move monitors count swap' 2
Seed-Text 'plans' 'host.json' '{"version":1,"plugins":[]}' 1
Seed-Text 'plans' 'bar.json' '{"version":1,"bars":[]}' 0
Seed-Text 'plans' 'screen.json' '{"version":1,"rice":"Seed","riceFolder":"C:\\rices\\seed","barsOff":false,"off":["pet"],"sources":{"bars":"a","widgets":"b","pet":"c","island":"d"},"palette":[{"name":"accent","color":"#7AA2F7"},{"name":"base","color":"#10101480"}],"start":{"ours":true,"winKey":true,"pinned":["firefox.exe"],"language":"pt-BR"},"bars":[{"monitor":"all","position":"bottom","mode":"float","thickness":56,"length":{"percent":false,"value":0,"fit":true},"margin":[8,8,8,8],"radius":18,"background":{"kind":"acrylic","tint":"#10101480","opacity":0.7},"foreground":"#FFFFFF","autohide":false,"hideNativeTaskbar":true,"left":[{"id":"start","config":{}}],"center":[{"id":"dock","config":{"icons":"line","labels":true}}],"right":[{"id":"tray","config":{"show":"promoted"}},{"id":"clock","config":{"format":"%H:%M"}}]}],"widgets":[{"kind":"clock","monitor":"primary","anchor":"top-right","x":40,"y":-40,"size":"large","style":"glass","tint":"#1A1B26","foreground":null,"accent":"#7AA2F7","settings":{"face":"flip","list":[1,2.5,true,"x"]}},{"kind":"photos","monitor":"2","anchor":"center","x":0,"y":0,"size":"medium","style":"clear","settings":{"folder":"assets/photos"}}],"pet":{"kind":"cat","coat":"tuxedo","color":null},"island":{"monitor":"primary","shows":["music","timer"],"tint":"#101014","foreground":"#FFFFFF","accent":"#7AA2F7"},"plugins":[],"appIcons":[{"program":"code.exe","file":"C:\\rices\\seed\\a.ico"}]}' 0
Add-Type -AssemblyName System.IO.Compression
function Seed-Zip([string] $File, [int] $Prefix, [hashtable] $Entries, [bool] $Deflate) {
    $memory = New-Object IO.MemoryStream
    $zip = New-Object IO.Compression.ZipArchive($memory, [IO.Compression.ZipArchiveMode]::Create, $true)
    $level = if ($Deflate) { [IO.Compression.CompressionLevel]::Optimal } else { [IO.Compression.CompressionLevel]::NoCompression }
    foreach ($name in ($Entries.Keys | Sort-Object)) {
        $stream = $zip.CreateEntry($name, $level).Open()
        [byte[]] $bytes = $Entries[$name]
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Dispose()
    }
    $zip.Dispose()
    Seed 'package' $File ([byte[]]@($Prefix) + $memory.ToArray())
}
# A 1x1 PNG header and the start of an MP4: what the reader looks at.
[byte[]] $png = 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 0x49, 0x48, 0x44, 0x52,
                0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 0x1F, 0x15, 0xC4, 0x89
[byte[]] $mp4 = [byte[]]@(0, 0, 0, 24) + $utf8.GetBytes('ftypisom') + (New-Object byte[] 20)
$riceToml = $utf8.GetBytes("[rice]`nname = `"Seed`"`n")
$cursor = [byte[]]@(0, 0, 2, 0, 1, 0, 32, 32, 0, 0, 4, 0, 4, 0, 0x30, 1, 0, 0, 22, 0, 0, 0) + (New-Object byte[] 304)
Seed-Zip 'rice-stored.bin' 0 @{ 'rice.toml' = $riceToml; 'assets/wall.png' = $png; 'assets/loop.mp4' = $mp4 } $false
Seed-Zip 'rice-deflated.bin' 0 @{ 'Seed/rice.toml' = $riceToml; 'Seed/cursors/arrow.cur' = $cursor; 'Seed/LICENSE' = $utf8.GetBytes('CC0') } $true
Seed-Zip 'plugin.bin' 1 @{ 'plugin.toml' = $utf8.GetBytes("[plugin]`nid = `"io.github.seed.p`"`n"); 'main.luau' = $utf8.GetBytes('return {}'); 'widget.slint' = $utf8.GetBytes('export component W {}') } $true
# A 3D model of one triangle, moved by a skeleton of one bone.
function Seed-Model([string] $File, [string] $Json) {
    $bin = New-Object IO.MemoryStream
    $out = New-Object IO.BinaryWriter($bin)
    foreach ($v in -1, 0, 0, 1, 0, 0, 0, 2, 0) { $out.Write([single]$v) }                        # places
    foreach ($i in 1..3) { foreach ($v in 0, 0, 0, 0) { $out.Write([byte]$v) } }                 # joints
    foreach ($i in 1..3) { foreach ($v in 1, 0, 0, 0) { $out.Write([single]$v) } }               # weights
    foreach ($v in 0, 1) { $out.Write([single]$v) }                                              # times
    foreach ($v in 0, 0, 0, 1, 0, 1, 0, 0) { $out.Write([single]$v) }                            # turns
    foreach ($v in 0, 1, 2, 0) { $out.Write([uint16]$v) }                                        # corners
    [byte[]] $numbers = $bin.ToArray()
    [byte[]] $text = $utf8.GetBytes($Json.Replace('SIZE', "$($numbers.Length)"))
    while ($text.Length % 4) { $text += [byte]0x20 }
    $whole = New-Object IO.MemoryStream
    $out = New-Object IO.BinaryWriter($whole)
    foreach ($v in 0x46546C67, 2, (28 + $text.Length + $numbers.Length), $text.Length, 0x4E4F534A) { $out.Write([uint32]$v) }
    $out.Write($text)
    foreach ($v in $numbers.Length, 0x004E4942) { $out.Write([uint32]$v) }
    $out.Write($numbers)
    Seed 'model' $File $whole.ToArray()
}
Seed-Model 'bone.glb' '{"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],"nodes":[{"name":"Head"},{"mesh":0,"skin":0}],"skins":[{"joints":[0]}],"materials":[{"doubleSided":true,"alphaMode":"BLEND","pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0,0.6]}}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2},"indices":5,"material":0}]}],"animations":[{"name":"Walk","channels":[{"sampler":0,"target":{"node":0,"path":"rotation"}}],"samplers":[{"input":3,"output":4,"interpolation":"LINEAR"}]}],"buffers":[{"byteLength":SIZE}],"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12},{"buffer":0,"byteOffset":48,"byteLength":48},{"buffer":0,"byteOffset":96,"byteLength":8},{"buffer":0,"byteOffset":104,"byteLength":32},{"buffer":0,"byteOffset":136,"byteLength":6}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5121,"count":3,"type":"VEC4"},{"bufferView":2,"componentType":5126,"count":3,"type":"VEC4"},{"bufferView":3,"componentType":5126,"count":2,"type":"SCALAR"},{"bufferView":4,"componentType":5126,"count":2,"type":"VEC4"},{"bufferView":5,"componentType":5123,"count":3,"type":"SCALAR"}]}'
foreach ($message in '{"jsonrpc":"2.0","id":1,"method":"status.get","params":{}}',
                     '{"jsonrpc":"2.0","id":1,"result":{"ok":true}}',
                     '{"jsonrpc":"2.0","id":2,"error":{"code":-32601,"message":"no"}}') {
    [byte[]] $body = $utf8.GetBytes($message)
    [byte[]] $length = [BitConverter]::GetBytes([uint32]$body.Length)
    Seed 'ipc' ("frame-{0}.bin" -f $message.Length) ([byte[]]@(7) + $length + $body)
}

# ---- run ------------------------------------------------------------------------------------------
$failed = @()
foreach ($name in $all) {
    $corpus = Join-Path $work "corpus\$name"
    $crashes = Join-Path $work "crashes\$name"
    New-Item -ItemType Directory -Force $corpus, $crashes | Out-Null
    $log = Join-Path $work "$name.log"
    $exe = Join-Path $bin "fuzz_$name.exe"
    Write-Host "fuzz $name ($Seconds s)..."
    # libFuzzer reports on stderr; PowerShell 5.1 would turn every line into an error.
    $arguments = "`"$corpus`" -max_total_time=$Seconds -max_len=65536 -timeout=10 -rss_limit_mb=2048 " +
        "`"-artifact_prefix=$crashes\\`" -print_final_stats=1"
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -NoNewWindow -Wait -PassThru `
        -RedirectStandardError $log -RedirectStandardOutput "$log.out"
    $code = $process.ExitCode
    $runs = (Select-String -Path $log -Pattern 'stat::number_of_executed_units:\s*(\d+)' | Select-Object -Last 1)
    $count = if ($runs) { $runs.Matches[0].Groups[1].Value } else { '?' }
    $found = @(Get-ChildItem $crashes -File -ErrorAction SilentlyContinue)
    if ($code -ne 0 -or $found.Count -gt 0) {
        $failed += $name
        Write-Host "  FAIL: exit $code, $($found.Count) artifact(s) in $crashes (log: $log)"
    }
    else {
        Write-Host "  ok: $count runs, corpus $(@(Get-ChildItem $corpus -File).Count) inputs"
    }
}
if ($failed.Count -gt 0) { throw "Fuzzing found problems in: $($failed -join ', ')" }
Write-Host "fuzz: $($all.Count) target(s), nothing found."
