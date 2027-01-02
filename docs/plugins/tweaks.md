# Tweaks (`kind = "tweak"`)

> [Português](../pt-BR/plugins/tweaks.md)

A tweak is **data**, not code: values in the user's registry (`HKEY_CURRENT_USER`) that Mira writes when a rice asks for the plugin, and **undoes** like any other change (`mira action rice.undo`, `mira restore`). Mira remembers the original of each value the first time it writes it, including "it did not exist", and that is what comes back.

```toml
schema = 1

[plugin]
id      = "io.github.you.extensions"
name    = "Show extensions"
version = "1.0.0"
api     = "^1.0"
kind    = ["tweak"]

[[tweak]]
key   = 'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced'
value = "HideFileExt"
type  = "dword"
data  = 0
restart_explorer = true
```

```toml
# rice.toml
[plugins]
requires = ["io.github.you.extensions"]
```

## Fields

| Key | Rules |
|---|---|
| `key` | `HKCU\...` or `HKEY_CURRENT_USER\...` (the prefix is optional); `/` counts as `\`. Only keys of the list below, or keys under them. Letters, digits, spaces and `_-.{}()&,'+`; up to 255 characters and 16 levels |
| `value` | the name of the value; printable ASCII without `\`, up to 128 |
| `type` | `dword` (an integer from 0 to 4,294,967,295) or `string` (up to 260 bytes) |
| `data` | the value |
| `restart_explorer` | optional: Explorer shows the change only after it restarts (Mira does **not** restart Explorer by itself; it tells the person) |

## Allowed keys

Under `HKEY_CURRENT_USER`:

| Key | For |
|---|---|
| `Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced` | Explorer, taskbar, Start menu |
| `Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons` | desktop icons |
| `Software\Microsoft\Windows\CurrentVersion\Search` | search |
| `Software\Microsoft\Windows\CurrentVersion\Feeds` | widgets/news |
| `Software\Microsoft\Windows\CurrentVersion\ContentDeliveryManager` | suggestions and tips |
| `Software\Microsoft\Windows\CurrentVersion\AdvertisingInfo` | advertising id |
| `Software\Microsoft\Windows\CurrentVersion\Themes\Personalize` | personalization |
| `Control Panel\Desktop` | desktop, animations, fonts |
| `Control Panel\Colors` | classic colors |
| `Control Panel\Mouse` | mouse |
| `Control Panel\Keyboard` | keyboard |
| `AppEvents\Schemes` | (no value: sounds belong to the rice, see below) |

To ask for another key, open an issue with the use case. A key is added only if nothing under it can start programs.

## Always refused

- **Any other root** (`HKLM`, `HKCR`...): tweaks never ask for administrator rights.
- **Blocked components**, at any level of the path: `Run`, `RunOnce`, `RunOnceEx`, `RunServices`, `RunServicesOnce`, `StartupApproved`, `Startup`, `Classes`, `CLSID`, `Policies`, `Environment`, `Volatile Environment`, `Winlogon`, `Windows NT`, `Image File Execution Options`, `SilentProcessExit`, `AppCompatFlags`, `App Paths`, `Shell Extensions`, `ShellServiceObjectDelayLoad`, `ShellExecuteHooks`, `ShellIconOverlayIdentifiers`, `Browser Helper Objects`, `Command Processor`, `Terminal Server`, `Services`, `Scripts`, `Shell Folders`, `User Shell Folders`, `FileExts`, `Internet Settings`, `Protocols`. The block list wins over the allowed list.
- **Values that start programs**, in any key: `Shell`, `Userinit`, `Load`, `Run`, `Debugger`, `AppInit_DLLs`, `SCRNSAVE.EXE`, `AutoRun`.
- **Values Mira already manages** (the tweak would fight it): `Wallpaper*`, `TileWallpaper`, `Transcoded*` (wallpaper), `AppsUseLightTheme`, `SystemUsesLightTheme` (light/dark mode), `EnableTransparency`, `ColorPrevalence` (appearance), `TaskbarAl`, `ShowTaskViewButton`, `SearchboxTaskbarMode` (taskbar), `Start_Layout`, `Start_TrackDocs`, `Start_IrisRecommendations` (Start menu), `RotatingLockScreen*`, `SubscribedContent-338387Enabled` (lock screen), and everything in and under `AppEvents\Schemes` (sounds). Use the rice's sections for them.
- **Texts** with environment variables (any `%`), network paths or URLs (`\\`, `//`), extensions of programs, scripts or libraries (`.exe`, `.dll`, `.ps1`, `.lnk`, `.msi`...) or names of launchers (`powershell`, `cmd`, `rundll32`, `mshta`, `regsvr32`...).

## How it is applied

- Tweaks are part of the same operation as the rice: `mira action rice.undo` undoes the whole rice, tweaks included.
- Only plugins that the rice asks for (`[plugins] requires`), that are installed and that were not stopped count. A version that does not meet the rice's requirement is left out, with a warning.
- Like the other sections, rices **add up**: applying another rice that does not ask for the tweak does not undo it. `mira restore` brings everything, tweaks included, back to how it was before the first rice.
