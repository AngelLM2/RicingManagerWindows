<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/mira-dark.svg">
    <img src="docs/images/mira.svg" width="340" alt="Mira">
  </picture>
</h1>

<p align="center">Make Windows look like yours. One click, and a way back.</p>

<p align="center">
  <a href="https://github.com/AngelLM2/Mira/releases/latest"><b>Download</b></a> ·
  <a href="docs/user-guide.md">Guide</a> ·
  <a href="docs/plugins/README.md">Plugins</a> ·
  <a href="README.pt-BR.md">Português</a>
</p>

![Mira on a Windows desktop](docs/images/tela-inteira.jpg)

## What it does

- **Looks:** wallpaper, colors, bar, widgets, pointers, icons and sounds change together. Sixteen come along, and you can make and share yours.
- **Bar and Start:** your own, on any edge of the screen, changed by dragging.
- **Widgets:** on the desktop, stretched to the size you want.
- **Pets:** one of them can be your mouse pointer, or a 3D model of yours.
- **Live wallpapers:** videos with sound, effects and particles.
- **Windows side by side**, with workspaces.
- **Study timer**, with Toggl and Discord.
- **Plugins**, each in a sandbox.

Everything can be undone: **Back to my Windows** brings back what you had before.

## Install

Get `Mira-<version>-setup.exe` from the [latest release](https://github.com/AngelLM2/Mira/releases/latest). It needs Windows 10 (2004 or newer) or 11, 64-bit, and no administrator. Updates arrive by themselves.

It is not code-signed yet, so Windows may warn you: **More info → Run anyway**.

> Mira was called Ricing Manager up to version 3.4. If you have it, it becomes Mira by itself and keeps your looks.

## Build

Native C++23, with Visual Studio 2022 and vcpkg:

```powershell
.\scripts\build.ps1 -Preset debug -Test
```

More in [Contributing](CONTRIBUTING.md) and the [documentation](docs/README.md).

## License

[GPL-3.0-or-later](LICENSE)
