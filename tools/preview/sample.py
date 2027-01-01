#!/usr/bin/env python3
"""Sample data for the preview (see README.md): writes what SettingsApp.cpp would put in `Api`.

    sample.py <page> [options] > data.json
    options: --pictures DIR (tokyo.png, diva.png, sakura.png, mocha.png...), --rice NAME, --narrow,
             --empty, --notice KIND, --set key=json
"""
import argparse
import json
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))

LOOKS = {
    "tokyo": dict(dark=True, bg="1A1B26", panel="24283B", line="3A4060", ink="DDE3FB", dim="A3ADD3", accent="7AA2F7", on="10131F", accent2="BB9AF7", accent3="F7768E"),
    "diva": dict(dark=True, bg="0B1026", panel="161D3D", line="2C3768", ink="E8FCFF", dim="A4B6D6", accent="2CD5C4", on="04211E", accent2="FF4FA3", accent3="7B5CFF"),
    "sakura": dict(dark=False, bg="FAF4ED", panel="FFFDF9", line="E3D5CB", ink="453F62", dim="6A6484", accent="A3506A", on="FFFAF3", accent2="286983", accent3="D7827E"),
    "mocha": dict(dark=True, bg="1E1E2E", panel="2A2B40", line="44465F", ink="E4E9FB", dim="ABB2CE", accent="F5C2E7", on="3A1F33", accent2="94E2D5", accent3="FAB387"),
}
NAMES = {"tokyo": "Tokyo Midnight", "diva": "Diva Stage", "sakura": "Sakura Dawn", "mocha": "Mocha Kawaii"}
BARS = {
    "tokyo": dict(position=1, thickness=48, length=1.0, auto=False, radius=14, gap=8, opacity=0.88, left=["start", "workspaces"], center=["windows"], right=["media", "tray", "network", "volume", "battery", "clock"]),
    "diva": dict(position=1, thickness=62, length=0.6, auto=True, radius=22, gap=10, opacity=0.86, left=["start"], center=["dock"], right=["separator", "tray"]),
    "sakura": dict(position=0, thickness=36, length=0.5, auto=True, radius=18, gap=8, opacity=0.95, left=["clock"], center=["media"], right=["battery"]),
    "mocha": dict(position=2, thickness=56, length=1.0, auto=False, radius=16, gap=8, opacity=0.95, left=["start", "workspaces"], center=["windows"], right=["volume", "battery", "clock"]),
}
WIDGETS = {"start": "Start button", "workspaces": "Workspaces (tiling)", "windows": "Open windows", "media": "Now playing", "volume": "Volume",
           "battery": "Battery", "clock": "Clock", "dock": "Dock", "separator": "Separator", "tray": "Tray", "cpu": "CPU", "memory": "Memory", "network": "Network"}


def look(name):
    return {"alert": "$#" + LOOKS[name]["accent3"], "sheet": "$#" + LOOKS[name]["panel"]} | {k: v if k == "dark" else "$#" + v for k, v in LOOKS[name].items()}


def bar(name):
    return dict(BARS[name], shown=True, tint="$#" + LOOKS[name]["bg"], ink="$#" + LOOKS[name]["ink"])


# The fields a row leaves out, as the window's code would send them: Slint's interpreter has no value for a missing one.
def whole(api):
    with open(os.path.join(HERE, "../../apps/settings/ui/api.slint"), encoding="utf-8") as f:
        text = f.read()
    with open(os.path.join(HERE, "../../apps/settings/ui/theme.slint"), encoding="utf-8") as f:
        text += f.read()
    fields = {name: re.findall(r"^\s+([a-z][\w-]*):\s*([^,\s]+),", body, re.M)
              for name, body in re.findall(r"^export struct (\w+) \{(.*?)^\}", text, re.M | re.S)}
    plain = {"bool": False, "int": 0, "float": 0, "string": "", "color": "$#000000", "image": "img:"}

    def fill(value, kind):
        if kind.startswith("["):
            return [fill(v, kind[1:-1]) for v in value]
        if kind not in fields:
            return value
        row = dict(value)
        for name, of in fields[kind]:
            if name in row:
                row[name] = fill(row[name], of)
            elif of in plain:
                row[name] = plain[of]
            elif of.startswith("["):
                row[name] = []
            elif of in fields:
                row[name] = fill({}, of)
        return row

    kinds = {name: kind for kind, name in re.findall(r"^\s+in(?:-out)? property <([^>]+)> ([\w-]+)", text, re.M)}
    return {name: fill(value, kinds.get(name, "")) for name, value in api.items()}


# What the pages of 3.x show besides: the parts of a look, widgets, pets, packs. Icons of the window stand for the
# pictures C++ draws.
def more(pic):
    def icon(name):
        return "img:" + os.path.abspath(os.path.join(HERE, "../../apps/settings/ui/icons", name + ".svg"))

    def drawn(ids, key):
        return [{"id": i, "name": n, "there": n == key, **({"picture": icon("paw")} if i else {})} for i, n in ids]

    plugin = "io.github.angellm2."
    return {
        "parts": [dict(id=i, on=i != "sounds", has=i != "lockscreen") for i in (
            "bar", "widgets", "pet", "island", "character", "wallpaper", "cursors", "appearance", "windows", "icons", "sounds", "lockscreen")],
        "material": 0, "material-samples": [pic("tokyo") or icon("photo")] * 7, "desk-count": 3,
        "desk-kinds": [dict(id=k, count=1 if k in ("clock", "weather", "music") else 0) for k in (
            "clock", "calendar", "music", "photos", "weather", "countdown", "habits", "tasks", "water", "moon", "system", "note", "eyes")],
        "pets": drawn([("", "None")] + [("cat:" + n.lower(), n) for n in ("Orange", "Black", "White", "Gray", "Siamese", "Calico", "Tuxedo", "Tabby")]
                      + [("eyes", "Eyes")], "Black"),
        "buddies": drawn([("", "None"), ("cat", "Kitten"), ("dog", "Puppy"), ("rabbit", "Bunny"), ("hamster", "Hamster")], "Kitten"),
        "buddy-elements": [dict(one, family=1) for one in drawn([("", "None"), ("brasa", "Brasa"), ("mare", "Mar\u00e9"), ("broto", "Broto"), ("faisca", "Fa\u00edsca")], "")],
        "buddy-models": [dict(one, family=2) for one in drawn([("", "None"), ("own:a", "A small robot with a long name"), ("own:b", "Dice")], "Dice")],
        "buddy-coats": drawn([("ginger", "Ginger"), ("gray", "Gray"), ("night", "Night"), ("cookie", "Cookie"), ("mocha", "Mocha")], "Ginger"),
        "island": True, "island-shows": ["music", "volume", "timer"],
        "cursor-style": 0, "cursor-set": 1, "cursor-sets": [icon("cursor")] * 9,
        "cursor-looks": [dict(kind=k, normal=icon("cursor"), link=icon("star"), busy=icon("refresh"), text=icon("edit")) for k in range(12)],
        "icon-pack": 1, "icon-packs": [dict(kind=k, pictures=[icon("files"), icon("monitor"), icon("binfull")]) for k in range(6)],
        "study-phase": "focus", "study-runs": True, "study-left": "24:58", "study-part": 0.8, "study-tone": "$#7C68F0", "study-today": "1 h 20 min", "study-streak": 12,
        "study-week": [dict(name=n, part=v) for n, v in zip("SSMTWTF", (0.2, 0.6, 0.0, 1.0, 0.4, 0.0, 0.7))],
        "study-subjects": [dict(id="s1", name="Mathematics", color="$#7C68F0", project=1), dict(id="s2", name="The history of Brazil, from 1889 to 1930", color="$#F27A6B", project=0)],
        "study-choices": ["No subject", "Mathematics", "The history of Brazil, from 1889 to 1930"], "study-chosen": 2, "study-goal": 120,
        "toggl-state": "on", "toggl-name": "someone@example.com", "toggl-projects": ["No project", "University, second year", "English"],
        "discord-on": True, "discord-showing": True, "discord-needs-app": True,
        "discord-cards": [dict(shown=True, first="Studying {subject}", second="{today} today", clock=True, says="Playing Ricing Manager",
                               **{"seen-first": "Studying The history of Brazil, from 1889 to 1930", "seen-second": "1 h 20 min today"})] * 3,
        "bar-state": "running", "update-state": "newest", "update-version": "3.4.0", "machine-icons": True,
    }


# The gallery, with the names and the words of the plugins that come along; one of each state.
def plugins(empty):
    folder = os.path.join(HERE, "../../plugins/examples")
    states = dict(weather="placed", clock="placed", battery="placed", clipboard="off", brasa="ready")
    states |= {"mini-tray": "stopped", "focus-mode": "on", "window-list": "approve"}
    rows = []
    for name in sorted(os.listdir(folder)):
        with open(os.path.join(folder, name, "plugin.toml"), encoding="utf-8") as f:
            said = dict(re.findall(r'^(id|name|version|description|category)\s*=\s*"([^"]*)"', f.read().split("[permissions]")[0], re.M))
        state = states.get(name, "new")
        rows.append(said | {"author": "Ricing Manager", "state": state, "installed": state != "new", "widget": name != "focus-mode",
                            "trouble": "stopped after failing too often" if state == "stopped" else "", "place": "Bottom bar" if state == "placed" else "",
                            "can-enable": state in ("on", "off"), "on": state == "on", "has-config": True, "update": name == "battery", "sensitive": name == "weather",
                            "permissions": [dict(name="net", description="Reach api.open-meteo.com", sensitive=True), dict(name="bar", description="Show a widget on the bar", sensitive=False)]})
    kinds = sorted({row["category"] for row in rows})
    return {"plugins": [] if empty else rows, "plugin-count": 0 if empty else len(rows), "plugin-categories": kinds,
            "plugin-category-names": ["All"] + [kind.capitalize() for kind in kinds], "plugin": next(row for row in rows if row["name"] == "Weather"), "plugin-look": "Tokyo Midnight",
            "plugin-places": [dict(index=0, position=1, monitor="", on=True), dict(index=1, position=2, monitor="DELL U2720Q", on=False)],
            "plugin-config": [dict(key="city", label="City", kind=6, value="S\u00e3o Jos\u00e9 dos Campos", help="Empty: where Windows says you are."),
                              dict(key="unit", label="Temperature in", kind=4, value="celsius", choices=["celsius", "fahrenheit"], choice=0), dict(key="wind", label="Show the wind", kind=3, value="true")]}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("page")
    p.add_argument("--pictures", default="")
    p.add_argument("--rice", default="tokyo")
    p.add_argument("--narrow", action="store_true")
    p.add_argument("--empty", action="store_true")
    p.add_argument("--notice", default="none")
    p.add_argument("--set", action="append", default=[])
    p.add_argument("--relative", action="store_true", help="pictures by their place in the repository (tests/settings/sample.json)")
    a = p.parse_args()

    def pic(name):
        f = os.path.join(a.pictures, name + ".png")
        return "img:" + os.path.abspath(f) if a.pictures and os.path.exists(f) else None

    def with_pic(row, field, flag, name):
        if pic(name):
            row[field] = pic(name)
            row[flag] = True
        return row

    rices = []
    for n in LOOKS:
        rices.append(with_pic(dict(
            name=NAMES[n], folder="C:\\Rices\\" + n, author="Ricing Manager", problem="", active=n == "tokyo", shareable=True, remembered=False,
            description={"tokyo": "A quiet night city: deep blue, one bright moon.", "diva": "A stage of teal and pink, with a dock that grows under the pointer.",
                         "sakura": "Paper, petals and a small island at the top.", "mocha": "Warm dark chocolate with a bar standing at the side."}[n],
            look=look(n), bar=bar(n), colors=["$#" + LOOKS[n][k] for k in ("accent", "accent2", "accent3", "ink", "panel")]), "preview", "has-preview", n))
    index = list(LOOKS).index(a.rice)
    b = BARS[a.rice]
    chips = lambda ids: [dict(id=i, label=WIDGETS[i], plugin=False) for i in ids]
    api = dict(
        page=a.page, version="1.9.0", connected=True, look=look("tokyo"), **{
            "edit-look": look(a.rice), "edit-name": NAMES[a.rice], "edit-folder": "C:\\Rices\\" + a.rice, "edit-active": True, "editing": not a.empty,
            "active-name": "Tokyo Midnight", "active-folder": "C:\\Rices\\tokyo", "original-captured": True, "original-when": "3 May, 21:10",
            "managed": ["appearance", "wallpaper", "cursors", "bar"], "managed-names": "Appearance · Wallpaper · Cursors · Bar", "can-undo": True,
            "status-lines": [dict(key="bar", state="running", detail=""), dict(key="video", state="off", detail=""), dict(key="plugins", state="running", detail="3")],
            "history": [dict(id=3, label="Tokyo Midnight", when="today, 20:14"), dict(id=2, label="Sakura Dawn", when="yesterday, 09:02")],
            "rices": [] if a.empty else rices, "seen-index": -1 if a.empty else index,
            "accent": "#" + LOOKS[a.rice]["accent"], "theme-mode": 4, "light-at": "07:00", "dark-at": "19:00",
            "palette-colors": [dict(color="$#" + LOOKS[a.rice][k], hex="#" + LOOKS[a.rice][k]) for k in ("accent", "accent2", "accent3", "ink", "dim", "line", "panel", "bg")],
            "transparency": 1, "windows-corners": 1, "windows-backdrop": 2, "windows-border": "palette.blue",
            "monitors": [with_pic(dict(key="A", label="DELL U2723", primary=True, x=0, y=0, w=1, h=1, rule=0), "preview", "has-preview", a.rice)],
            "match-choices": ["all", "primary"], "match-labels": ["Every monitor", "Main monitor"],
            "rules": [with_pic({"match": "all", "match-index": 0, "match-label": "Every monitor", "kind": 0, "source": "wallpapers/city.png", "fit": 0, "color": "#1A1B26",
                                "contrast": 1, "saturation": 1, "speed": 1, "vignette": 0.2, "parallax": 0.3, "live": True,
                                "particles": [dict(kind=1, color="", count=60, size=1, speed=0.5, glow=True)]}, "preview", "has-preview", a.rice)],
            "selected-rule": 0, "has-wallpaper": True,
            "cursors-managed": True, "cursors-source": "cursors/Bibata (12 files)", "cursor-previews": [dict(role=r, image="img:" + os.path.abspath(os.path.join(HERE, "../../apps/settings/ui/icons/cursor.svg"))) for r in ("Normal", "Help", "Busy", "Text", "Link", "Move")],
            "sound-pack": 0,
            "sound-rows": [{"event": e, "file": f, "silent": s, "heard": 2 if s else 0 if f else 1} for e, f, s in (("notification", "sounds/ping.wav", False), ("error", "", True), ("warning", "", False), ("device-connect", "sounds/in.wav", False), ("device-disconnect", "sounds/out.wav", False), ("logon", "", False))],
            "lock-image": "wallpapers/city.png", "lock-tips": 1,
            "lock-kinds": [{"id": i, "on": i != "photos"} for i in ("calendar", "weather", "moon", "countdown", "photos")], "lock-widgets": True, "lock-side": 1,
            "lock-cards": [{"id": i, "x": x, "y": y, "width": w, "height": 0.2} for i, x, y, w in (("calendar", 0.716, 0.13, 0.24), ("weather", 0.716, 0.35, 0.24), ("moon", 0.716, 0.57, 0.11), ("countdown", 0.846, 0.57, 0.11))],
            "icon-desktop-rows": [dict(key=k, file=f) for k, f in (("this-pc", "icons/pc.ico"), ("recycle-bin", "icons/bin.ico"), ("recycle-bin-full", ""), ("network", ""), ("user-files", "icons/home.ico"), ("control-panel", ""))],
            "icon-folder-rows": [dict(key=k, file=f) for k, f in (("desktop", ""), ("documents", "icons/doc.ico"), ("downloads", "icons/down.ico"), ("pictures", ""), ("music", ""), ("videos", ""))],
            "icon-app-rows": [dict(key="firefox.exe", file="icons/fox.ico")], "icon-type-rows": [], "icon-machine-rows": [dict(key="folder", file=""), dict(key="drive", file="")],
            "bar-names": ["Bottom bar · Every monitor"], "selected-bar": 0, "bar-look": bar(a.rice),
            "bar": {"monitor": "all", "monitor-index": 0, "position": b["position"], "mode": 0, "thickness": b["thickness"], "length-percent": True, "length": 100, "margin-top": 0, "margin-right": 8,
                    "margin-bottom": 8, "margin-left": 8, "radius": b["radius"], "background": 0, "tint": "palette.base", "opacity": int(b["opacity"] * 100), "foreground": "", "hide-native": True,
                    "style": 1, "length-auto": b["auto"], "left": chips(b["left"]), "center": chips(b["center"]), "right": chips(b["right"])},
            "widget-choices": [dict(id=k, label=v) for k, v in WIDGETS.items()], "widget-labels": list(WIDGETS.values()),
            **plugins(a.empty),
            "actions": [dict(name="rice.apply", label="Apply a rice"), dict(name="bar.toggle", label="Show or hide the bar"), dict(name="launch.app", label="Open an app")], "action-labels": ["Apply a rice", "Show or hide the bar", "Open an app"],
            "hotkeys": [{"keys": "Win+Alt+D", "action": "rice.apply", "rice": "Tokyo Midnight"}, {"keys": "Ctrl+Alt+B", "action": "bar.toggle", "problem": "Another program uses these keys."}],
            "rules-list": [dict(when=0, at="19:00", action="rice.apply", rice="Tokyo Midnight"), dict(when=1, action="bar.toggle"), dict(when=3, monitor="primary", action="bar.toggle")],
            "tiling-enabled": True, "tiling-layout": 1, "tiling-workspaces": 5, "tiling-gap": 10, "tiling-outer-gap": 14, "tiling-master": 55, "tiling-border": True, "tiling-animations": True,
            "tiling-keys": [dict(command=c, keys=k, problem="") for c, k in (("focus-left", "Ctrl+Alt+Left"), ("focus-right", "Ctrl+Alt+Right"), ("workspace", "Ctrl+Win+#"), ("close", ""))],
            "tiling-rules": [dict(app="Calculator.exe", action=0, workspace=1), dict(app="Spotify.exe", action=2, workspace=4)],
            "processes": [dict(name=n, pid=1, memory=f"{m:.1f} MB", cpu=c, role=r, part=m / 38.0) for n, m, c, r in (("rmw-settings", 16.2, "0.4%", "This window"), ("rmw-bar", 11.4, "0.1%", "The bar"), ("rmw-core", 5.1, "0.0%", "The core"), ("rmw-tiler", 3.3, "0.0%", "Organizes the windows"), ("rmw-pluginhost", 2.0, "0.0%", "Weather"))],
            "memory-total": 38, "recent-problems": [], "data-folder": "C:\\Users\\me\\AppData\\Local\\RicingManager",
            "autostart": True, "keep-in-tray": True, "start-win-key": True,
            "start-ours": True, "start-pinned": [dict(id="1", name="Firefox"), dict(id="2", name="Terminal")], "dock-pinned": [dict(id="1", name="Firefox")], "bar-has-dock": "dock" in b["center"],
            "notice": {"kind": a.notice, "detail": "Tokyo Midnight" if a.notice not in ("failed", "not-saved") else "the file is in use", "can-undo": a.notice == "applied"},
        })
    api |= more(pic)
    for n in ("seen", "edit", "lock"):
        with_pic(api, n + "-picture", "has-" + n + "-picture", a.rice)
    for s in a.set:
        k, v = s.split("=", 1)
        api[k] = json.loads(v)
    text = json.dumps({"Api": whole(api), "window": {"wide": 860 if a.narrow else 1280, "own-frame": True}}, indent=1 if a.relative else None)
    print(text.replace(os.path.abspath(os.path.join(HERE, "../..")) + os.sep, "") if a.relative else text)


main()
