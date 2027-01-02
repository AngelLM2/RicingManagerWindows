# rmw::domain — pure C++ model of a rice: parsing, validation, rules. Never includes <windows.h>
# (docs/history/03 §3).

find_package(tomlplusplus CONFIG REQUIRED)

rmw_add_library(domain
    SOURCES
        src/BarReader.cpp
        src/Color.cpp
        src/CursorFiles.cpp
        src/Diagnostics.cpp
        src/GraphicsCards.cpp
        src/Identifiers.cpp
        src/Images.cpp
        src/MonitorSelector.cpp
        src/Parts.cpp
        src/PathRules.cpp
        src/PluginApi.cpp
        src/PluginManifest.cpp
        src/Rice.cpp
        src/RiceMerge.cpp
        src/RiceParser.cpp
        src/RiceWriter.cpp
        src/SemVer.cpp
        src/SoundFiles.cpp
        src/Splits.cpp
        src/Settings.cpp
        src/TomlReader.cpp
        src/Tweaks.cpp
    PUBLIC_DEPS
        rmw::base
    PRIVATE_DEPS
        tomlplusplus::tomlplusplus
)
rmw_add_pixels(rmw_domain SOURCES src/CursorArt.cpp src/IconArt.cpp src/SoundArt.cpp DEPS rmw::base)
