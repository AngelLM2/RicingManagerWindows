# User guide

> [Português](pt-BR/guia.md)

A look (a *rice*) is one folder, or one `.rice` file, with everything Mira changes: wallpaper, colors, bar, widgets, pointers, icons and sounds. You apply it, undo it and share it.

## Install, update, uninstall

- **Install:** run `Mira-<version>-setup.exe`. No administrator. Programs go to `%LOCALAPPDATA%\Programs\Mira`, your data to `%LOCALAPPDATA%\Mira`.
- **Update:** it arrives by itself, and a card in the corner of the screen tells you. **Settings → New versions of Mira** has *By itself*, *Tell me first* and *Never*.
- **Uninstall:** it asks whether to bring back the Windows look you had and whether to keep your data. Windows' taskbar always comes back.

Coming from Ricing Manager? Your data stays in `%LOCALAPPDATA%\RicingManagerWindows`, and the `rmw` command still works.

## First steps

1. Open **Mira** from the Start menu.
2. Pick a look and press **Apply**.
3. Didn't like it? **Home → Undo**. To have your own Windows again: **Back to my Windows**.

What you change yourself in Windows' Settings while a look is on stays as you set it.

**Home → What is on** has a switch for each part. One that is off stays as Windows has it, with the next looks too.

## The bar

- **Right click → Customize:** drag the pieces, pull the edge to make it thicker, carry it to another side of the screen.
- To **start from a ready bar**, go to **On the screen → Bar**.
- **Start button:** four tiles, the little one with two eyes, or the M. Choose it in **On the screen → Bar**.
- **Pin an app:** right click an open one. Drag the icons to change their order.
- **Open as administrator:** right click the app, or Ctrl+Shift and a click.
- **The network, the volume, the battery and the clock** open Mira's own panels. To have Windows' back: **Settings → Mira's own panels**.
- **Something went wrong?** **Ctrl+Alt+Win+T** turns the bar off and brings Windows' taskbar back.

When the bar hides Windows' taskbar, its button and the Win key open Mira's Start. **On the screen → Bar → Start** goes back to Windows' own.

## Widgets, pets and the island

- **Widgets:** add them with a click, drag them on the desktop, pull an edge to stretch. A right click changes the style. What you write in them stays on your PC and never goes with a look you share.
- **Pet on the bar:** a cat or one of the creatures. A click pets it, a drag carries it, and a right click has **Modify**.
- **Friend of the mouse:** it is your pointer and stays with any look. In games and full-screen films your arrow comes back by itself.
- **Island:** music, the volume of each app, a timer, tasks and a shelf for files, at the top of the screen.
- **Words of the song:** off until you press the **T** beside the music's buttons.

## Wallpaper

A picture, a slideshow, a video or a color for each monitor, with effects and particles if you want. Videos pause when you can't see them and on battery.

- **Sound:** off until you turn on **Play the video's sound**.
- **Two graphics cards:** choose the one that draws in **Settings → Graphics card**.
- **Wallpaper Engine:** your videos play as they are; of scenes and web wallpapers, only the picture is used. Looks with them can't be shared, because they belong to their authors.

## Pointers, sounds, icons and the lock screen

- **Pointers:** ready styles in any color, or a folder of yours.
- **Sounds:** ready packs, or your own `.wav` for each event.
- **Icons:** ready packs, or your own `.ico`. Every folder and drive of the PC too, if you turn that on in **Settings**; Windows then asks for administrator.
- **Lock screen:** a picture, with widgets drawn on it if you want. Anyone who turns the PC on sees them.

## Windows side by side

Turn on **Organize the windows** in the **Windows** page. Pull the edge between two windows to resize both; drag one over another to move it. Turning it off puts every window back.

Workspaces work **like Linux** (1 to 9 on each monitor) or **like a Mac** (Windows' own desktops).

| Key | What it does |
|---|---|
| Ctrl+Alt+arrows | Focus the window that way |
| Ctrl+Alt+Shift+arrows | Move the window that way |
| Ctrl+Win+Left / Right | Previous / next workspace |
| Ctrl+Win+number | Go to that workspace |
| Ctrl+Win+Shift+number | Send the window there |
| Ctrl+Alt+F | Float, or tile again |
| Ctrl+Alt+M | The whole screen, and back |
| Ctrl+Alt+Space | Next arrangement |
| Ctrl+Alt+Enter | Make it the main window |

All of them can be changed. Windows of apps running as administrator are only tiled in **Advanced mode**, and Windows asks first.

## Files

**Files**, in the Start menu, is a window for your folders in the look's colors, with the usual keys, search and undo. It opens from Mira's bar and Start. **Settings → Open folders in our own window** goes back to Windows' own.

## Study

A timer of focus and breaks, on the island, as a widget and in **Settings → Study**.

- **Toggl Track:** paste the API token from your Toggl profile. It is kept in Windows' vault.
- **Discord:** choose the name, the two lines and how many days ago the clock began. Discord has to be open. Nothing is shown until you turn it on.

## Plugins

- **Creature:** lives inside your bar. Point at it and press the pencil to choose which one, its coat and how far it walks.
- **Quick notes:** click, write, **Ctrl+Enter**. They stay on this PC.
- **Weather, copied texts, the volume of each app** and **focus mode**, which calms the desktop in one click.

The creatures grow with the time you focus in **Study**: cub, young (5 hours), grown (25) and legend (100).

**Use** puts one on your bar. **Install from a file…** takes a `.rmwp` from someone else: you see what it asks for before it runs, and it runs in a sandbox. To make one, see [Plugins](plugins/README.md).

## Share a look

**Share** makes a `.rice` file; **Import a .rice…** adds one. Every file in it is checked before anything is written.

## When something goes wrong

- **Safe mode:** hold **Shift** while Windows signs in. Nothing is applied by itself.
- **Diagnostics → Make a support bundle** makes a zip for an [issue](https://github.com/AngelLM2/Mira/issues), without your user name.

## Privacy

Mira sends nothing about you. It uses the internet only for:

- new versions (GitHub);
- the weather widget (open-meteo.com gets the place you wrote, rounded);
- the words of a song, if you turn them on (lrclib.net gets its name and the artist's);
- Toggl, if you connect it;
- plugins you allowed.

## Command line

```text
mira apply <folder>         apply a look          mira status             what is managed
mira restore --original     your own Windows      mira history            what you can go back to
mira import <file.rice>     add a shared look     mira pack <folder>      make a .rice
mira plugin install <x>     a .rmwp or a folder   mira apps               installed apps
mira part bar off           a part out            mira update             look for a new version
```

`mira --help` lists everything. To write a look or the settings by hand, see [File formats](formats.md).
