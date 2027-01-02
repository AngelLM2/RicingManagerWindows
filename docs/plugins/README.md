# Plugin author guide

> [Português](../pt-BR/plugins/README.md) · [Documentation index](../README.md)

Plugins can provide bar widgets and skins, tweaks, actions, and rules. The bar's built-in widgets and plugins use the same data and actions; the clock and battery in [plugin examples](../../plugins/examples) are built-in widgets rewritten as plugins. The examples come with the app and show on the Plugins page of its window.

The plugin API is at version **1.1**.

## Plugin kinds

| Kind | Purpose | Runs code? |
|---|---|---|
| `bar.widget` | A `.slint` component, optionally fed by a Luau script | Yes, in `rmw-plugin-host` |
| `bar.skin` | Starting values for a `[[bar]]`: dimensions, background, corners, and widgets | No |
| `tweak` | Allow-listed HKCU registry values applied and undone like other changes | No |
| `action` | Named actions (`<id>:<action>`) for hotkeys, rules, and CLI | Yes |
| `rule` | A script that observes providers and invokes actions | Yes |

A plugin can combine kinds.

## Where the code runs

- **The bar and the core never run plugin code.** Scripts run in `rmw-plugin-host.exe`, in one Luau sandbox per plugin: no files, no direct network, no processes, no `loadstring`, read-only libraries.
- **Three limits** hold each plugin: 16 MB of memory per VM, 50 ms of processor time per callback, and a process watchdog. If the whole host hangs it is restarted, and a plugin that brings it down twice in five minutes is stopped.
- A plugin that fails three times in five minutes is **stopped** until it is enabled again (`mira plugin enable <id>`). The other plugins and the bar go on.
- A widget's `.slint` goes through a **validator** before the bar compiles it: no `import` (only names from `std-widgets.slint`), images only from the plugin's folder, no `Timer`, no windows, no endless animations.

Details in the [security model](security.md).

## Get started

```powershell
mira plugin new widget C:\code\my-widget --id io.github.you.my-widget
mira plugin dev C:\code\my-widget          # runs from the folder; reloads on save (< 1 s); shows the log
```

To see the widget on the bar, add it to a rice:

```toml
[plugins]
requires = ["io.github.you.my-widget"]

[[bar]]
right = ["io.github.you.my-widget", "clock"]
```

and apply the rice (`mira apply <rice-folder>`). Saving `main.luau` or `widget.slint` reloads it.

Templates: `widget`, `action`, `rule`, `tweak`, and `skin`. Those with a script come with `rmw.d.luau` (the types of the API), `.luaurc`, and `.vscode/`, so the editor completes names and checks types with luau-lsp. The [template repository](../../plugins/template) is the `widget` template, ready to become a repository of yours.

| Command | Purpose |
|---|---|
| `mira plugin validate <folder>` | Check the manifest, that the script compiles, the widget's `.slint`, and the images it uses |
| `mira plugin pack <folder> [--out file.rmwp]` | Create a package to share (without the editor's files) |
| `mira plugin install <folder\|file.rmwp> [--yes]` | Install; shows the requested permissions and asks |
| `mira plugin remove <id>` | Uninstall and delete plugin storage |
| `mira plugin approve <id>` | Approve permissions; an update that asks for **more** waits for a new approval |
| `mira plugin enable <id>` | Turn on actions and rules without a rice; start a stopped plugin again |
| `mira plugin disable <id>` | Undo `enable`; a plugin the applied rice uses keeps running |
| `mira plugin dev <id> --stop` | Stop running a plugin from its folder |
| `mira plugin list` / `mira plugin status` | What is installed, approved, running or stopped, and why |
| `mira action <id>:<action>` | Call a plugin action, as a hotkey does |

## Reference

- [manifest.md](manifest.md): all of `plugin.toml`, [bar skins](manifest.md#skin-kind--barskin) included.
- [api.md](api.md): the Luau `rmw.*` API, providers, and actions.
- [widgets.md](widgets.md): the widget's `.slint`: what is allowed, types, images, callbacks, panels.
- [tweaks.md](tweaks.md): allowed keys, what is always refused, how it is undone.
- [security.md](security.md): the security model and the limits.

## Publish

- Community plugins are **not** kept in this repository (only the official examples). Publish in your own and share the `.rmwp`.
- Ask **only for the permissions you use**: sensitive ones (such as `media`, `windows.list`, and `window.close`) and network access are highlighted at install.
- Give a clear `license`, credit icons and images, and set a `homepage` (https).
- Use semantic versions. An update that asks for more permissions makes the person approve again.
