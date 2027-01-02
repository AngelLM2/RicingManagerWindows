# Ricing Manager for Windows — user guide

Ricing Manager changes how Windows looks — wallpaper (pictures, slideshows, video), light/dark mode
and colors, cursors, Windows' taskbar or bars of your own — as a **rice**: one folder (or one
`.rice` file) with the whole look, that you apply, undo and share. Everything it changes can be put
back as it was.

> Em português: as seções seguem a mesma ordem da janela do app; o app inteiro fala português
> (Configurações → Idioma).

## Install and uninstall

- **Install:** run `RicingManager-<version>-setup.exe`. It needs no administrator rights: the
  programs go to `%LOCALAPPDATA%\Programs\Ricing Manager`, your data to
  `%LOCALAPPDATA%\RicingManagerWindows`. The official rices are added to your library (you can
  untick that).
- **Update:** new versions arrive by themselves. Every few hours Ricing Manager looks at its page on
  GitHub. When there is one, a card in the corner of the screen says so, with **Update now**, **Later** and what
  is new; you never have to go and look. Left alone, it is installed when nobody has used the PC for a while (or
  as you sign in), and the bar and the wallpaper come back as they were. **Settings → New versions**
  has the choice (*By itself*, *Tell me first*, *Never*) and a button to look now. Running a new setup
  yourself works too: it stops Ricing Manager, replaces the programs and starts it again if it started
  with Windows. Your rices and settings stay. (Up to 3.1.0 there were no automatic updates: from there,
  run the new setup once.)
- **Uninstall** (Settings → Apps, or the Start menu): it asks whether to **restore the Windows look
  you had before** (wallpaper, colors, cursors, taskbar) and whether to **keep your data**. Windows'
  own taskbar always comes back, as it was (not left auto-hidden). If you keep the rice on screen and
  remove your data, the files it shows (pictures, pointers, sounds) stay in
  `%LOCALAPPDATA%\RicingManagerWindows\store`, because Windows uses them. A note of how your Windows looked
  stays next to that folder (`RicingManagerWindows.original.json`), so installing Ricing Manager again
  and restoring the original Windows still brings back your own.

## First steps

1. Open **Ricing Manager** from the Start menu.
2. **Rices** lists your library. Pick one — *Tokyo Midnight*, *Blink*, *Sakura Dawn*,
   *Matcha Garden*… — and press **Apply**. It takes a second or two.
3. Don't like it? **Home → Undo** goes back to exactly how things were before that change (pressing
   it again brings the change back). **Restore the original Windows** goes back to your own Windows.

Before Ricing Manager changes something, it notes how you had it, so it can always go back. What you
change yourself afterwards (in Windows' Settings, while a rice is on) is yours: Ricing Manager leaves
it as you set it, and a restore keeps it.

## The window

| Page | What it does |
|---|---|
| **Home** | The applied rice, your rices as large cards, what the bar and the widgets are made of (glass, crystal, smoke, metal, pearl, glossy Aero glass, a plain color), how one look gives way to another, a switch for each part (*What is on*), Undo, the history |
| **Rices** (Home → *Manage rices*) | Apply, edit, duplicate, share (**Share…** makes a `.rice` file), import (**Import a .rice…**), save your current look as a rice |
| **Colors** | Light/dark (or on a schedule), accent color, transparency |
| **Wallpaper** | Per monitor: a picture, a slideshow folder, a video or a color; how it fits; when videos pause |
| **Cursors** | Twelve sets of pointers in any colors (soft, neon, two colors, glass, a cat's paw, a sword, a magic wand, a rocket, hearts, pixels, a round spot, classic), ready colors to click, or a folder of your own (`install.inf`, or one file per cursor), and their size. On the applied rice they change as you click |
| **Bar** | **Edit on the screen**, ready bars to start from, colors to click; the numbers are under *More options* |
| **Widgets** | What stands on the desktop: clock, calendar, music, photos, weather, countdown, habits, tasks, water, moon, system, note, eyes, study |
| **Pet and island** | A friend for the mouse (a kitten, a puppy, a bunny or a hamster), its coat, size and sounds; a cat (eight coats, detailed or in large pixels) or a pair of eyes that walks on the bar; an island at the top of the screen, and its shape; the app's character, on or off |
| **Plugins** | A gallery, each drawn as it looks on the bar: one button puts it there. Click a card for the bars it is on, its settings, what it may do, and uninstall. **Install from a file…** for a `.rmwp` |
| **Hotkeys and rules** | A hotkey or a rule (time of day, battery, a monitor plugged in) runs an action: apply a rice, toggle dark mode, next wallpaper, open an app… |
| **Diagnostics** | What runs and how much memory it takes, recent problems, **Make a support bundle** |
| **Settings** | Language, start with Windows, the tray icon |

Changes to a rice are saved as you make them; **Apply** puts them on the screen, and the strip over the
page says when something waits for it. When the rice you edit is the applied one, its bar, widgets, pet
and island follow each change by themselves.

## On the screen itself

- **The icons of the apps** are dragged along the dock, to either side of any other, pinned or only open. A pinned one
  stays where you leave it, before or after the open ones; one that is only open, until it is closed.
- **Right click on the bar → Customize.** The bar's pieces, and each app of its dock, can be dragged to another
  place (beside the clock, between two others...), or out of the bar to take them off; new ones are dragged from the
  panel. Pull the bar's inner edge to make it thicker and its ends to make it longer or shorter; carry the bar along
  its edge, a little away from it, or to another side of the screen. Styles and colors are chosen by looking. **Undo** goes back one step at
  a time.
- **What you write in the widgets:** click the button of an empty one (*Choose the city*, *Create a habit*...), the **+** of a
  list, or what is there already (the city's name, the countdown, the note) to change it. The **x** at the end of a line
  takes it off the list, and the water has a **+** and a **-** while the mouse is on it.
- **Widgets:** drag one anywhere (they line up with each other); a right click changes its size, what it is made of
  (glass, crystal, smoke, metal, pearl, Aero, a plain color or nothing) and what it shows, or takes it off. Photos without a
  card are prints left on the desktop: a click brings another one. What you write in them is yours: it stays in
  `%LOCALAPPDATA%\RicingManagerWindows\widgets.json` and never goes along with a rice you share.
- **The pet** walks along the bar's edge, sits, washes a paw and naps. It climbs on a menu that opens over it. A click
  pets it, a drag carries it around, a right click changes its coat, its size, or how it is drawn.
- **The friend of the mouse** is yours, not a look's: it stays with any of them, and with none. It **is** the pointer:
  its raised paw is the tip, on a small dot that Windows itself moves, so what you click is exactly there. It runs with
  your hand, pats what you click, rolls into a ball as you turn the wheel (the hamster runs in one of its own), holds its
  toy while you drag, and gets hearts if you stroke it with small turns of the mouse. It sits, lies down and sleeps as
  you rest. Over a text or an edge the cursor is Windows' own. In a game, a full-screen film or the lock screen it
  leaves and your arrow is back, as it is when you choose "Beside the arrow": then it runs after it. Its sounds have a
  volume of their own, down to none. It hears the mouse only, never the keyboard.
- **The island** is cut out of the top of the screen (or a pill under it). In a bar at the top with nothing in its
  middle it takes that place; under any other bar there it is a pill. It shows the
  cover, the name and the beat of what plays. Under the mouse it opens: the music, the volume of each app, a timer,
  your tasks, and a shelf where files wait to be picked up somewhere else. It hides while a window is where it would
  be, or a game fills the screen.
- **The words of a song** come as it is sung, in the island and in the music widget. They are off until you ask for
  them (the **T** beside the music's buttons, or a right click on the widget), because they come from the internet:
  see *Privacy*.
- **The character** (two eyes on the Start button and in the island) is optional: right click on the bar or on the
  island → *Show the character*. Without it the Start button is four small tiles, and the island a clean cut-out.

## Only the parts you want

**Home → What is on** has a switch for each part of a look: bar, widgets, pet, island, character, wallpaper, cursors, colors,
the windows of other apps, icons, sounds and lock screen. Off, Windows has that part back as it was on the first day,
and it stays off with the next looks too, until you turn it on. The bar also has it in its right-click menu (*Use
Windows' taskbar*) and in the tray icon's menu. **Back to my Windows** turns every switch on again for the next look.

## Rices

- **Import a `.rice`** someone shared: Rices → *Import a .rice…*. Every file in it is checked
  first, in a process of its own: names, sizes, types, and the pictures and cursors themselves. A
  package that tries anything odd (files outside its folder, links, programs, a "zip bomb") is
  refused and nothing of it stays.
- **Share yours:** *Share…* on its card makes a `.rice` file (a zip) with the rice and the files it
  uses.
- **Your Rice** is a kit: the Diva Stage colors, cursors and bar with no picture of ours.
  *Duplicate* it, then choose your own wallpaper in **Wallpapers → Choose…**. The picture is copied
  into your copy and stays on your PC.
- **Restore the original Windows** brings back what you had: the theme you had selected (Settings
  shows it selected again), your mouse pointers as you had them (your own pointer style and size
  included), your sounds, icons, lock screen and wallpaper. Your own files are put back where they
  were; Ricing Manager keeps a copy only for when one of them was deleted. A rice never touches your
  recent colors or your pointer style behind your back. Windows' own defaults never take the place of
  anything of yours: a theme file of yours that is gone comes back as its colors and its name, and a
  picture that is gone with its copy leaves the one on screen. The message says what stayed, and what
  was kept the way you changed it.
- A rice is plain text (`rice.toml`) plus its files; the format is in the
  [README](../README.md) and in `docs/03-arquitetura.md`.

## Video wallpapers

A video plays behind the desktop icons and pauses by itself when it is not seen (a full-screen app
or game, the desktop covered, the screen off or locked) and on battery, where the rice's still
picture shows instead. After two minutes paused, its memory is given back.

## Live wallpapers: effects and particles

**Its sound** is off until you want it: **Visual → Wallpaper → Play the video's sound**, with its volume and a button to
hear it. It stops with the picture, and while a full-screen app is in front, the screen is locked or the energy saver is on;
unless you say otherwise, it is also quiet while another app plays. The same video on several monitors is heard once. To mute
every wallpaper on this PC, use **Wallpaper sound** in the menu of the tray icon (or a shortcut for it). In a `rice.toml`:
`mute = false`, `volume = 60` and `quiet_for_others = true` in `[wallpaper.policy]`.

**With two graphics cards**, **Settings → Graphics card** chooses the one that draws live wallpapers: automatic, the one that
saves energy, the fastest, or one by its name (`[graphics]` in `settings.toml`). Nothing else of Ricing Manager needs one.

In **Visual → Wallpaper**, a picture, a video or a color can have **effects** (brightness, contrast,
saturation, hue, blur, a parallax that follows the mouse, a slow zoom, a vignette; a video also has
a speed) and **particles** over it: sparkles, stars, snow, rain, petals, fireflies, magic dust,
music notes, hearts or bubbles, each with its own color, amount, size, speed and an optional glow.
Ricing Manager draws them behind the desktop icons; Windows keeps the plain picture underneath. A
still picture costs nothing once drawn, and what moves pauses like a video.

## Wallpaper Engine

If you have Wallpaper Engine, **Wallpapers → From Wallpaper Engine…** lists the wallpapers it has on
this computer (read where Steam keeps them; nothing is downloaded or changed). If yours are
somewhere else, **Look in a folder…**. A video plays as it is; a scene or a web wallpaper only plays
inside Wallpaper Engine, so its picture is used, with a slow zoom (add particles to bring it to
life). Those wallpapers belong to their authors: a rice that uses one is marked as yours alone, and
it cannot be shared or packed.

## Sounds and icons

- **Sounds:** a rice can give its own `.wav` for each of Windows' sounds (notification, new mail,
  device connected, the Recycle Bin, the folder click...) or silence them. In **Sounds**, *Choose a
  .wav…* for an event, ▶ to hear it, *Silent* for none; **Silence for the events above that have no
  sound of their own** silences the rest.
  At the top, six **packs** give every event a sound at once: Glass, Wood, Drops, Arcade, Gentle and Aero.
  ▶ on a card plays three of them; a click on it chooses it, and **Windows' sounds** goes back. A sound of
  your own, or *Silent*, still counts for its event. ▶ on a row plays what you would hear, Windows' own
  sounds too; press it again to stop. The packs are made by Ricing Manager itself: a rice you share says only
  the pack's name (`[sounds] pack = "glass"`, or `wood`, `drops`, `arcade`, `soft`, `aero`).
- **Icons:** in **Icons**, a rice can change the desktop's icons (This PC, the Recycle Bin empty and
  full, Network, your user folder, Control Panel), your folders' (Desktop, Documents, Downloads,
  Pictures, Music, Videos) and a program's: write its file name (`firefox.exe`) and choose an `.ico`.
  Your own shortcuts to it take the icon (in your Start menu, on your desktop and pinned to the
  taskbar), and Ricing Manager's bar, dock and Start show it too. **File types** work the same way
  (`txt`): their files show the icon. Only `.ico` files, checked first.
  At the top, six **packs** draw all of them at once, in the look's colors: Aero, Soft, Line, Paper, Neon and Pixel,
  for the desktop, your folders and the PC's disks, with nothing to download. An `.ico` of your own still counts for
  its icon. (`[icons] pack = "soft"`, with `color` and `second` for colors of your own.)
- **Every folder and drive (advanced):** a rice can also change the icon of every folder and every
  drive, for every user of the PC. Turn on **Folder and drive icons for the whole PC** in
  **Settings** first; Windows then asks for administrator each time a rice changes them or you
  restore. Ricing Manager is not signed: the prompt says "unknown publisher".
- **Other apps' windows:** at the end of **Visual → Colors**, a rice can give every app's window
  (Windows 11) its corners, border color, title bar and title colors, a Mica or Acrylic title bar and
  dark title bars, and leave some programs out. Ricing Manager sets them from the outside while it
  runs; when it closes or you restore, Windows' own come back. Apps running as administrator keep
  theirs.
- **Lock screen:** in **Visual → Lock screen**, a rice can give the lock screen its own picture
  (`.jpg` or `.png`) or turn **Windows Spotlight** on, and show or hide the fun facts and tips.
- **Widgets on the lock screen:** on the same page, switch on the calendar, the weather, the moon, a
  countdown or your photos, and choose the left or the right side. They are drawn into the picture,
  dressed as the rice's widgets: nothing of ours runs on the lock screen and nothing there can be
  clicked. Whoever turns the PC on sees what is in the picture, so choose what you do not mind showing.
  Windows draws its own clock. The picture is made again when the day, the look, your photos or the
  screen change, and at most about once an hour for the weather; while the PC sleeps it stays as it was.
  Without a picture of its own, the rice's wallpaper is used, or your own lock screen picture. Windows
  Spotlight changes the picture by itself, so it does not go with widgets. If you choose another
  picture in Windows' Settings, yours stays.
- Restoring brings back the sounds, icons and lock screen picture you had (with Spotlight, your
  "Picture" comes back first, then Spotlight is turned on again and moves on to its next picture
  when Windows gets one). Windows' own sounds, icons and pictures are never copied
  into a rice you share.

## Bars of your own

A rice can hide Windows' taskbar and show its own bars, with Start, your windows, the system tray,
the clock, media, volume, network, battery and more (plugins add widgets). In **On the screen → Bar**,
a ready bar gives all of it at once: **Windows** (apps in the middle), **Dock** (floating, icons
that grow under the mouse), **Island** (a pill at the top), **Thin** or **Side**; your colors and
pinned apps stay when you try another. A dock shows the apps you pin (**Pin an app…**, or right
click an open one → **Pin to the bar**; drag any icon to change their order) and every app with a window open; a bar can be **auto** long, as long as what it shows, and it grows and shrinks
smoothly as apps come and go. Each window shows its app's icon in its own colors, and a highlight slides to
the one in front; point at one to read the window's title. The volume and the battery are only their drawing:
point at one for the number, or turn the wheel over the volume to change it. The arrow opens a panel with the apps running in the
background, with their names; click and right-click work as in Windows' own. The apps you open from the bar (its
Start, the dock) live on their own: if the bar stops, they stay open. Every bar keeps
maximized windows clear of it (the dock included); under **More options** they can go under it instead, like
under a bar drawn over the desktop. **If anything goes
wrong, Ctrl+Alt+Win+T** turns the bar off and brings Windows' taskbar back. If the bar hangs or
stops, Windows' taskbar comes back in under a second.

### What the network, the volume, the battery and the clock open

A click on one of them opens a panel of ours, in the bar's colors, where Windows' own flyout used to come:

- **The network, the volume or the battery** open the same panel, each at its own part: the Wi-Fi (on and off,
  the networks around with the nearest first, a click to join, the password asked right there, **Forget** and
  **Disconnect**), Bluetooth and airplane mode when the PC has the radios, the volume with where the sound plays and
  each app's own, the brightness of a laptop's screen, and the battery. What your PC does not have is not
  there. A company's network, which asks for more than a password, opens Windows' own page.
- **The clock** opens the month, with your countdowns marked and your tasks under it: the arrows, the wheel or the
  keyboard's arrows go through the months, and a click ticks a task.

Esc, a click anywhere else or a click on the same place closes them. Passwords go to Windows and nowhere else: they are
never written down by Ricing Manager. On recent Windows 11, Windows only tells the networks around with **Location**
on; the panel says so and takes you there. Notifications stay Windows', one click away in both panels. To have
Windows' own flyouts back: **Settings → Ricing Manager's own panels**, or `[panels]` with `ours = false` in
`settings.toml`.

## A Start of your own

When your bar hides Windows' taskbar, its Start button and the Win key open **Ricing Manager's** Start: all your
apps and a search (type, then Enter), your pinned apps (right click an app → **Pin**, or **Pin an app to
Start…** in the window), your folders, Settings and the power buttons, in the rice's colors. Win with any other key (Win+E, Win+L, Win+arrows...) stays Windows', and if the
bar stops the Win key is Windows' again by itself. Prefer Windows' own? **On the screen → Bar → Start** brings it back
for that rice, and **Settings** gives Windows the key alone. With **Windows'** Start, a rice can choose its layout
(more pins or more recommendations) and hide the recent files and tips; restoring brings back what you had.

## Files: a window of your own for your files

`rmw-files.exe` (**Files** in the Start menu) shows your folders in the colors of the look you applied, light or
dark. Windows' Explorer stays where it was: nothing in it is changed.

- **The side** has your folders, the disks with how full they are, and the Recycle Bin (Windows' own window of it).
  **Home** shows them as cards, with the files you opened last.
- **The path** at the top is made of buttons; a click beside them (or Ctrl+L) turns it into a box to write in.
- **Search:** writing filters the folder; Enter looks in the folders inside it too, up to 2,000 results, with *Stop*.
- **Large icons or a list**, in the order you choose. Pictures and videos show what is in them; everything else has the
  icon Windows gives it, so a look's icon pack shows here too.
- **The mouse and the keys** are the usual ones: Ctrl and Shift, a band around many, F2 to rename, Del to the Recycle Bin,
  Ctrl+C, X and V (with Explorer and other apps too), Ctrl+Z to undo what was done in this window, Ctrl+Shift+N for a
  folder, F5, Alt and the arrows to go back, forward and up, letters to jump to a file. Files can be dragged in and
  out: to the same disk they move, to another they are copied; Ctrl copies, Shift moves.
- **Shift+Del** deletes for good, and Windows asks first, always. What to do about a name that is taken, a folder that
  needs an administrator, and the progress of a large copy are Windows' own windows too.
- **Settings → Open folders in our own window** (on; off is `[files] use_ours = false` in `settings.toml`): folders opened from our
  bar and our Start open here, and Win+E too while the Win key opens our Start. It is on from the start, and Windows' own
  choice of who opens folders is never touched.

It is one process for all its windows, and it ends with the last of them. What you copied stays to be pasted.
**Not in it yet:** tabs, the inside of a `.zip`, tags, and the shared desktop's shortcuts (the Desktop folder shows yours).

## Tiling: windows side by side

In **Windows**, turn on **Organize the windows**. Every app window then takes a place beside the
others, with a small gap; turning it off puts every window back where it was. Choose the arrangement you
like: halves, all the same size, a main one (at the side, in the middle or on top), columns, rows, an
accordion that opens the window you are in, one at a time, or **My own**, where you draw the places: pull a
line to change the sizes, cut a place in two or take it out.

It is yours on the screen too: pull the edge between two windows and both change, live; drag a window by its
title over another and a sheet shows where it will land — on one side of it, or in the middle to trade places.
What you change stays when windows open and close, until you choose another arrangement, and a minimized
window comes back to its place. Dialogs, windows of a
fixed size and the apps you list under **Apps** float; apps running as administrator are left alone.
An app that will not get smaller than a size of its own (Discord, Spotify...) gets that room and the
others share the rest; when they cannot all fit, none goes off the screen. A window in full screen (a
browser's F11, a video, a game) is left alone. With **Animations** on (and Windows' own animation
effects), windows slide to their places: a workspace that comes in, two that trade places, the ones that
make room for a window that opens. The new one appears in its place at once.

Workspaces:

- **Like Linux** (the default): workspaces 1 to 9 on each monitor. Ctrl+Win+3 shows workspace 3 of
  the monitor you are on; the windows of the others hide (and come back with their dialogs). Add the
  **Workspaces (tiling)** widget to your bar to see the ones in use and click to go there.
- **Like a Mac**: Windows' own virtual desktops, sliding as usual (Ctrl+Win+arrows, or Ctrl+Win+3 to
  go to the third). Windows does not let a program move another app's window to another desktop:
  for that, use Win+Tab.

The keys it comes with (all of them can be changed or turned off on the page; # is a number):

| Key | What it does |
|---|---|
| Ctrl+Alt+arrows | Focus the window that way (past the last one: the next monitor) |
| Ctrl+Alt+Shift+arrows | Move the window that way |
| Ctrl+Win+Left / Right | Previous / next workspace |
| Ctrl+Win+# | Go to workspace # |
| Ctrl+Win+Shift+# | Send the window to workspace # |
| Ctrl+Alt+F | The window floats (again: it is tiled again) |
| Ctrl+Alt+M | The window takes the whole screen, and back |
| Ctrl+Alt+Space | Next layout: halves, a main window and a stack, columns, one at a time |
| Ctrl+Alt+Enter | The window becomes the main one |

Dragging a window onto another swaps them; dropping it on another monitor moves it there. AltGr is
never taken for Ctrl+Alt, so it keeps typing characters. If the tiler stops for any reason, every
hidden window shows again by itself.

Windows does not let an ordinary program move the windows of apps running as administrator, nor hear
the keys typed into them. **Advanced mode** (on the same page) tiles them too: each time tiling
starts, Windows asks for your permission. If you say no, tiling goes on without them.

## Studying: focus, breaks, Toggl and Discord

A timer of focus and breaks, on the island, on the desktop (the **Study** widget) and in **Settings → Study**. Pick
the subject, press start; the break comes by itself, and a longer one after a few focuses. It keeps how much you
studied each day and of what. Only focus counts: a pause does not, and neither does a PC that went to sleep.

- **Toggl Track** counts it too: press **Connect Toggl**, paste the API token from the end of your Toggl profile, and
  each subject goes there with its name (and its project, if you pick one). Without the internet it is sent later. The
  token stays in Windows' vault on this PC.
- **Discord** shows what you write, in your words: two lines for when you study, for the breaks and, if you want, for
  the rest of the day; `{subject}` and `{today}` are filled in. The name is yours too ("Playing" anything you like), and
  the clock may have begun as many days ago as you want. Discord has to be open on this PC. Nothing is shown
  until you turn it on.

## Plugins

Plugins add widgets, bar skins, tweaks, actions and rules. Fifteen come with the app: another clock, the weather, the
processor, the battery, the internet's speed, the song that plays, the volume of each app, your open windows, a small
tray, the texts you copied, a focus mode and four creatures. **Use** puts one on the bar of the look on the screen, next
to the clock; drag it from there. A look with more than one bar asks which. Others come as `.rmwp` files.

- **Copied texts** keeps nothing until you turn it on there. Then the last ones stay in memory only, and never what a
  password manager marks as secret.
- One that stopped says why, and **Try again** starts it. The ones that come with the app update themselves with it,
  unless you changed them or the new one asks for something more: then they wait for your click.
- Installing shows **what the plugin asks for** (for example: to see the titles of your windows, or
  to reach a weather site). Its script runs only once you approve. An update that asks for more
  needs a new approval.
- Scripts run apart from everything else, in a sandbox, with limits on memory and time. A plugin
  that misbehaves is stopped and named on screen; it cannot touch the bar, the rest of Ricing
  Manager or Windows.
- Writing plugins: `docs/plugins/` (also installed with the app).

## Hotkeys and rules

In the window (**Hotkeys and rules**) or in `%LOCALAPPDATA%\RicingManagerWindows\config\settings.toml`.
Ricing Manager keeps its icon in the tray, next to the clock: a click opens the window, the right
click has **Start with Windows** and **Restore the original Windows**. **Exit** closes Ricing
Manager, its window included. To have nothing running when there are no hotkeys, rules or schedule,
turn off **Keep the icon in the tray** in Settings.

### As administrator

A right click on an app of the bar, or of our Start, has **Open as administrator** when Windows would open it so; Windows
asks first, as always. Ctrl+Shift and a click on the bar do the same.

## When something goes wrong

- **Safe mode:** hold **Shift** while Windows signs in, or it starts that way by itself after 3
  crashed starts in a row. Nothing is applied automatically, and *Restore the original Windows* is
  at hand.
- **Diagnostics → Make a support bundle** gathers logs and settings (your user name removed) into a
  zip you can attach to an issue. Nothing is ever sent by Ricing Manager.
- Logs: `%LOCALAPPDATA%\RicingManagerWindows\logs`.
- Everything from the command line: `rmw status`, `rmw restore --original`, `rmw action bar.on`.

## Privacy

Ricing Manager sends nothing about you anywhere. The only network requests are: the look for a new version, about
every few hours (GitHub is asked for a file and is told only "RicingManager", with nothing about you or your PC; like any site, it sees your IP address;
**Settings → New versions → Never** ends it); the weather widget's, while one is on your
desktop or in the lock screen picture (open-meteo.com gets the place you wrote, rounded to about a kilometer, and
nothing else); the words of what
plays, only after you turn them on (lrclib.net, an open site without accounts, gets the song's name and the artist's,
and nothing else); and those of plugins you allowed to reach a site, made for them by Ricing Manager, within limits.

## Command line

```text
rmw apply <folder>         apply a rice          rmw status             what is managed
rmw restore --original     the original Windows  rmw history            what you can go back to
rmw import <file.rice>     add a shared rice     rmw pack <folder>      make a .rice to share
rmw plugin install <x>     a .rmwp or a folder   rmw apps               installed apps (for launch.app)
rmw part                   what is on            rmw part bar off       a part out of every look
rmw update                 look for a new one    rmw update install     install it now
rmw study focus History    begin to study        rmw study toggle       pause, or go on
```

`rmw --help` lists everything.
