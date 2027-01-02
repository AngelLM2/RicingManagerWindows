# rmw-bar.exe — the custom taskbar (docs/history/04 M3): a worker the core supervises; it never runs
# plugin code (docs/history/12 §3). Needs the pinned Slint SDK (.\scripts\fetch-deps.ps1 -Name slint).

include(RmwSlint)
include(RmwEmbed)
include(RmwScreens)
if(NOT RMW_HAVE_SLINT)
    message(STATUS "rmw-bar is not built: no Slint SDK (run .\\scripts\\fetch-deps.ps1 -Name slint)")
    return()
endif()

# Everything but main, so the bar's own tests link it too.
add_library(rmw_bar_ui STATIC
    src/Almanac.cpp
    src/AppBarSpace.cpp
    src/AppFaces.cpp
    src/AppLook.cpp
    src/AskCore.cpp
    src/Backdrop.cpp
    src/BarApp.cpp
    src/BarPanel.cpp
    src/BarWindow.cpp
    src/BuddyVoice.cpp
    src/BuddyWindow.cpp
    src/BuiltUi.cpp
    src/CalendarPanel.cpp
    src/ControlPanel.cpp
    src/Customizer.cpp
    src/Desk.cpp
    src/DeskCard.cpp
    src/DeskFeeds.cpp
    src/DeskWindow.cpp
    src/DockWidget.cpp
    src/DotPointer.cpp
    src/Folders.cpp
    src/GhostWindow.cpp
    src/Http.cpp
    src/Island.cpp
    src/IslandWindow.cpp
    src/LockWidgets.cpp
    src/Lyrics.cpp
    src/LyricsClient.cpp
    src/MediaWidget.cpp
    src/MenuWindow.cpp
    src/MouseEar.cpp
    src/Notice.cpp
    src/Offscreen.cpp
    src/PanelLook.cpp
    src/PanelSamples.cpp
    src/PanelWords.cpp
    src/Panels.cpp
    src/OwnModel.cpp
    src/Personal.cpp
    src/StudyLink.cpp
    src/PetWindow.cpp
    src/PictureFile.cpp
    src/Pictures.cpp
    src/PluginBridge.cpp
    src/PluginPanel.cpp
    src/PluginWidgets.cpp
    src/PopupMenu.cpp
    src/Prompt.cpp
    src/RiceEdits.cpp
    src/ScreenWatch.cpp
    src/SlintPlatform.cpp
    src/StartMenu.cpp
    src/SystemWidgets.cpp
    src/Tooltip.cpp
    src/TrayForwarder.cpp
    src/TrayHost.cpp
    src/TrayPanel.cpp
    src/TrayWidget.cpp
    src/Trim.cpp
    src/Weather.cpp
    src/WeatherClient.cpp
    src/WidgetKinds.cpp
    src/Widgets.cpp
    src/WindowList.cpp
    src/WinKeyHook.cpp
    src/WorkspacesWidget.cpp
)
target_include_directories(rmw_bar_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(rmw_bar_ui PUBLIC
    rmw::bar
    rmw::base
    rmw::domain
    rmw::model
    rmw::platform
    rmw::plugins
    rmw::providers
    rmw::settings_model
    rmw::tiling
    rmw::updates
    Slint::Slint
    dwmapi
    gdi32
    iphlpapi
    runtimeobject
    ole32
    powrprof
    secur32
    shcore
    shell32
    advapi32
    user32
    windowscodecs
    winhttp
    winmm
)
rmw_embed_bar_ui(rmw_bar_ui "${CMAKE_CURRENT_SOURCE_DIR}/ui" "${PROJECT_SOURCE_DIR}/apps/settings/ui/fonts/Onest.ttf")
rmw_build_screens(rmw_bar_ui "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    desk island popup tip prompt start customize tray-panel icon notice bar bar-column control calendar)
rmw_configure_target(rmw_bar_ui)
rmw_add_pixels(rmw_bar_ui
    SOURCES
        src/Glass.cpp
        src/Material.cpp
        src/Panel.cpp
        src/Pet.cpp
        src/PetCat.cpp
        src/PetFriend.cpp
        src/Prints.cpp
        src/Surface.cpp
        src/Water.cpp
    DEPS
        rmw::bar
        rmw::base
        rmw::domain
        rmw::providers
        Slint::Slint
)

add_executable(rmw_bar_app src/main.cpp)
set_target_properties(rmw_bar_app PROPERTIES OUTPUT_NAME "rmw-bar")
target_link_libraries(rmw_bar_app PRIVATE rmw_bar_ui)
rmw_use_slint_runtime(rmw_bar_app)
rmw_configure_target(rmw_bar_app)
