# rmw::providers — what the system is doing (CPU, memory, network, battery, volume, media, windows,
# virtual desktops, monitors), read the same way for the bar's own widgets and for plugins
# (docs/history/12 §1, dogfooding). Windows only; no UI toolkit.

find_package(wil CONFIG REQUIRED)

rmw_add_library(providers
    SOURCES
        src/Brightness.cpp
        src/BrightnessRules.cpp
        src/Clipboard.cpp
        src/Loudness.cpp
        src/Media.cpp
        src/MediaTime.cpp
        src/Mixer.cpp
        src/Outputs.cpp
        src/RadioRules.cpp
        src/Radios.cpp
        src/System.cpp
        src/Volume.cpp
        src/Wifi.cpp
        src/WifiRules.cpp
        src/Windows.cpp
        src/Workbench.cpp
    PUBLIC_DEPS
        rmw::base
    PRIVATE_DEPS
        WIL::WIL
        dwmapi
        iphlpapi
        ole32
        oleaut32
        shell32
        gdi32
        runtimeobject
        shcore
        user32
        wbemuuid
)
rmw_add_pixels(rmw_providers SOURCES src/Pixels.cpp DEPS rmw::base)
