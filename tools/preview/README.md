# Preview: the window and the pictures without Windows

Draws `apps/settings/ui` with the renderer the app uses, filled with sample data, and the official rices'
pictures. For looking while drawing; the real window is still what counts.

You need the [Slint C++ SDK](https://github.com/slint-ui/slint/releases) for your system (the version in
`cmake/`), nlohmann/json's headers, Python 3 and a C++20 compiler. Keep them, and what they make, outside
the repository.

```sh
# The window
clang++ -std=c++20 -O1 -I$SLINT/include/slint -I$JSON/include tools/preview/Preview.cpp \
    -L$SLINT/lib -lslint_cpp -Wl,-rpath,$SLINT/lib -o $OUT/preview
python3 tools/preview/sample.py home --pictures $OUT/pictures --rice tokyo > $OUT/home.json
$OUT/preview apps/settings/ui/app.slint $OUT/home 1280 812 1 $OUT/home.json 900   # home-0.ppm

# The pictures (macOS)
clang++ -std=c++20 -O2 -fobjc-arc tools/preview/ArtPreview.mm rices/art/Pictures.cpp \
    -framework Foundation -framework CoreGraphics -framework CoreImage -framework ImageIO -o $OUT/art
$OUT/art blink 0.4 1920 $OUT/blink.png

# The bars and the tray's panel (C++23; what the build embeds, drawn with sample data)
cmake -DFOLDER=$PWD/apps/bar/ui -DFONT=$PWD/apps/settings/ui/fonts/Onest.ttf -DOUT=$OUT/EmbeddedUi.cpp -P cmake/RmwEmbed.cmake
clang++ -std=c++23 -O1 -I$SLINT/include/slint -Iapps/bar/src -Ilibs/bar/include -Ilibs/domain/include \
    -Ilibs/base/include -Ilibs/providers/include tools/preview/BarPreview.cpp $OUT/EmbeddedUi.cpp \
    libs/bar/src/Source.cpp libs/bar/src/Geometry.cpp apps/bar/src/WidgetKinds.cpp \
    -L$SLINT/lib -lslint_cpp -Wl,-rpath,$SLINT/lib -o $OUT/barpreview
$OUT/barpreview $OUT/bar 2   # bar-windows.ppm, bar-dock.ppm, bar-island.ppm, bar-status.ppm, bar-side.ppm, bar-tray.ppm
```

- `Preview.cpp` says what the steps are (time, clicks, wheel, keys). An enum (`page`, the notice's `kind`)
  cannot be set from data: change its default in a copy of `ui/api.slint`.
- `sample.py --help` lists the sample's options (rice, narrow window, empty library, notices).
- `coverage.py` lists what `Api` declares and no page uses, against another version of the UI.
- `tests/settings/FitTests.cpp` opens every page with the same data at the sizes screens give the window, in both
  languages, and fails where something is cut or lies over something else. After changing `sample.py`:
  `python3 tools/preview/sample.py home --relative > tests/settings/sample.json`.
