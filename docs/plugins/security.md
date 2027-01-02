# Plugin security

> [Português](../pt-BR/plugins/seguranca.md)

Plugins come from anyone, and the model starts there: **a malicious plugin must not get more than the permissions the person approved**, and a broken one must not bring down the bar, the core or Windows. This page is for those who write plugins, those who review them, and those who want to know what they are installing. Vulnerabilities: [SECURITY.md](../../SECURITY.md).

## Layers

| Layer | What it guarantees |
|---|---|
| **Kinds** | skins and tweaks are data and never run anything; only Luau scripts run code, and only in `rmw-plugin-host` |
| **The golden rule** | the bar and the core **never** run plugin code. The bar gets values through a pipe and draws them; the core gets requests for actions and checks them |
| **Luau sandbox** | no `io`, files, processes, registry, direct network, `loadstring`/`load`/`dofile`/`require`/`getfenv`/`setfenv`/`debug`; read-only libraries; one VM per plugin |
| **Permissions** | each provider, action, network domain and the storage are checked **on every call** against what the person approved |
| **Host process** | a Job with a ceiling of 256 MB, **not allowed to create processes**, ended with the core; strict mitigations (no dynamic code, only DLLs signed by Microsoft after start, no extension points, no remote or low-integrity images); a watchdog that restarts it if it hangs for 8 s |
| **`.slint` validator** | what enters the bar is only interface: no imports of files, images outside the folder, `Timer`, windows or endless animations; size limits ([widgets.md](widgets.md#what-the-validator-allows)) |
| **Manifest and tweak validators** | unknown keys are errors; tweaks only in `HKCU`, from an allowed list, with a block list that wins over it ([tweaks.md](tweaks.md)) |

## Permissions and approval

- Installing (`mira plugin install`) shows **everything** the plugin asks for, with the sensitive ones highlighted, and asks. Without approval the plugin stays installed but its script does not run (`mira plugin approve <id>` later).
- An update that asks for **more** than was approved stays stopped until it is approved again; one that asks for less runs with less.
- The script gets the **intersection** of what the manifest asks for and what was approved.
- `clipboard` has its own rules: no network, no storage, and off until the person turns it on ([api.md](api.md#the-clipboard)).
- Sensitive (highlighted): `clipboard`, `audio.apps`, `media`, `windows.list` and `tray` (privacy: what you copy and listen to, the titles of your windows, the tips of the tray, such as "3 new messages"), `window.close` (an effect you will feel), any `network` domain.
- Window icons (`"window:<id>"`) need `windows.list`, and tray icons (`"tray:<id>"`) need `tray`: the icon also tells what is open.
- `mira plugin dev` also asks before it runs a folder that wants permissions.

## Network

The script never opens connections. The host makes the request for it, and only:

- over `https://` on port 443, to a declared and approved domain (IP addresses and local names are refused in the manifest already; the host also refuses names that resolve to local addresses);
- without redirects, cookies, Windows credentials or a proxy (on a network that reaches the Internet only through a proxy, plugins are offline);
- at most 4 requests at once and then 1 every 10 s per plugin, 4 in progress, body sent ≤ 64 KB, response ≤ 1 MB;
- without headers the host controls (`Host`, `Cookie`, `Content-Length`, `Connection`, `Proxy-*`, `Sec-*`...).

## Limits (and what happens past them)

| Resource | Limit | Past it |
|---|---|---|
| VM memory | 16 MB | error in the script ("not enough memory") |
| Loading the script | 200 ms of processor time | tried again 3 times; then it stays stopped |
| Each callback | 50 ms of processor time | the callback is interrupted (counts as a failure) |
| Failures | 3 in 5 min | the plugin is **stopped** until `mira plugin enable` |
| The whole host | 256 MB, 8 s without answering | the host is restarted; a plugin that was running in two falls within 5 min is stopped |
| Timers / `rmw.on` handlers | 64 / 64 | error in the script |
| Widget updates | 1 every 250 ms per place (clicks: at once) | grouped |
| Storage | 1 MB | the `set` fails |
| Log | 50 lines / 10 s, 1 KB per line | dropped (a long line is cut) |
| Values that leave | 64 KB per text, 16 levels, 10,000 elements; widget text 4 KB, lists 256 | error in the script |
| Script / `.slint` / image | 256 KB / 64 KB / 2 MB and 1024 px | the script does not start; the bar leaves the widget out; the image is not shown |

When the host falls, the core knows which plugin was running (a shared record the host updates before each callback) and blames that one, not the others.

## What the bar accepts from the host

- Only connections from the `rmw-plugin-host.exe` in the same folder (the path of the process at the other end of the pipe is checked).
- Each value is checked again against the type declared in the manifest; images only from the plugin's folder (the final path, after links are resolved), or window and tray icons.
- Panels: one at a time, only after a click (the host checks), with the same `.slint` validator as the widget and in the bar's own window.
- Window actions (`window.*`) are decided by the bar at the moment of the click, for windows it lists itself; `tray.click` reaches only icons the bar's tray knows.

## What the core accepts from the host

- Only the actions on the list of actions for plugins, and only if the plugin has the permission (the host checks; the core checks again that it is a plugin action).
- `rice.apply` applies only a rice **from inside the plugin's folder**, through the same validator and the same engine (snapshot and undo) as any rice.

## Updates of the plugins that come with the app

When it starts, Mira replaces an installed plugin with the newer version that came with it **if** that version asks for nothing beyond what was approved **and** the installed files are the ones the app itself put there (SHA-256 of their content). Otherwise, the window offers the update.

## Reviewing a plugin

1. `mira plugin validate <folder>`: the checks made at install. It does not read the panel's `.slint`; read that file yourself (the bar validates it before showing it).
2. Read `[permissions]`: does each item have a reason in the plugin? What is the network for, and to which domains?
3. Read the `.luau`: what goes into `rmw.http`, what goes to `rmw.storage`, which actions it calls and when (on a click or by itself).
4. Tweaks: each `[[tweak]]` says exactly the key and the value; `mira restore` undoes them.
5. Images and licenses: credits for everything the plugin did not create.
