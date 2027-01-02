# Release checklist

> [Português](pt-BR/qa-checklist.md)

## Automatic

```powershell
.\scripts\format.ps1
.\scripts\build.ps1 -Preset debug -Test
.\scripts\build.ps1 -Preset asan -Test
.\scripts\fuzz.ps1 -Seconds 120
.\scripts\package.ps1
foreach ($s in 'unit','system','bar','plugins','tray','video','settings','packages') { .\scripts\sandbox.ps1 -Preset debug -Suite $s }
.\scripts\sandbox.ps1 -Preset release -Suite installer
```

## On a real PC

1. Install, open from Start, and apply each official look.
2. Use the tray's icons: clicks, menus and tips.
3. Play a video wallpaper: it pauses in a full-screen app and comes back. With sound, listen around the loop and unplug the headphones.
4. With two graphics cards, choose each one in Settings.
5. Import a `.rice` and install a `.rmwp`.
6. Try the hotkeys, a rule, and safe mode (Shift while signing in).
7. Plug in a second monitor with another scale, unplug it, and plug it back.
8. Connect Toggl and Discord.
9. Update from the version before.
10. Uninstall, asking for the old Windows look.
