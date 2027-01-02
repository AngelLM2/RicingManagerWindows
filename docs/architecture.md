# Architecture

> [Português](pt-BR/arquitetura.md)

Mira applies a *rice* (settings and files) to Windows. The window and the command line talk to the core; modules turn each part of the rice into changes. The bar, the video, the tiling and the plugins each have a process of their own, so one that stops does not take the others along.

```mermaid
flowchart LR
    UI[Window / command line] --> Core[Core]
    Core --> Engine[Engine and modules]
    Engine --> Windows[Windows APIs]
    Core --> Store[State and history]
    Core --> Workers[Bar / wallpaper / tiler]
    Core --> Host[Plugin host]
```

| Folder | What is in it |
|---|---|
| [apps/](../apps/) | the programs: core, command line, window, files, bar, wallpaper, tiler, plugin host, elevated helper |
| [libs/domain/](../libs/domain/), [libs/engine/](../libs/engine/) | what a rice is, and how it is applied and undone |
| [libs/modules/](../libs/modules/), [libs/platform/](../libs/platform/) | one module for each part of Windows, and everything that calls Win32 |
| [libs/ipc/](../libs/ipc/), [libs/client/](../libs/client/) | how the processes talk |
| [libs/storage/](../libs/storage/), [libs/package/](../libs/package/) | data on disk, and `.rice` and `.rmwp` packages |
| [libs/plugins/](../libs/plugins/), [libs/scripting/](../libs/scripting/) | plugins and their scripts |
| [rices/](../rices/), [plugins/](../plugins/) | the official looks, example plugins and the plugin template |
| [tests/](../tests/), [fuzz/](../fuzz/), [scripts/](../scripts/) | tests and tools |

## Names

The project was called Ricing Manager. The programs are still `rmw-*.exe` and the C++ namespace is still `rmw`, so that updates and the data of who already had it keep working.

## Applying and undoing

1. The engine notes how each thing is before it changes it.
2. Each module plans its changes and applies them.
3. The history keeps what is needed to go back, one step or to the person's own Windows.

What the person changes outside Mira is left alone. A copy of their original Windows stays beside the data folder, in `Mira.original.json`.

Nothing is injected into other programs, and no system file is changed.

## Tests

Unit tests run anywhere Windows does. The ones that change real settings run in [Windows Sandbox](../tests/system/README.md). Packages and parsers have fuzz targets.

The reasons behind each decision are in [history/adr](history/adr/), in Portuguese.
