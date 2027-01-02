# rmw::modules — what each feature does to Windows, written against rmw::ports (docs/history/03 §3-4).

rmw_add_library(modules
    SOURCES
        src/Appearance.cpp
        src/Cursors.cpp
        src/Export.cpp
        src/Icons.cpp
        src/LockScreen.cpp
        src/RegistryFields.cpp
        src/Sounds.cpp
        src/Taskbar.cpp
        src/Tweaks.cpp
        src/Wallpaper.cpp
    PUBLIC_DEPS
        rmw::base
        rmw::domain
        rmw::engine
        rmw::json
        rmw::ports
)
