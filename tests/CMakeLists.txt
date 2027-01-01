find_package(GTest CONFIG REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(unofficial-luau CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)
find_package(wil CONFIG REQUIRED)
include(GoogleTest)

add_executable(rmw_unit_tests
    unit/AppearanceTaskbarTests.cpp
    unit/BarEditTests.cpp
    unit/BarTests.cpp
    unit/BuddyTests.cpp
    unit/CheckedCastTests.cpp
    unit/ControlsTests.cpp
    unit/ConsoleTests.cpp
    unit/CursorFilesTests.cpp
    unit/CursorArtTests.cpp
    unit/CursorsModuleTests.cpp
    unit/DatabaseTests.cpp
    unit/DeskStretchTests.cpp
    unit/DeskTests.cpp
    unit/DomainValueTests.cpp
    unit/ErrorTests.cpp
    unit/ExportTests.cpp
    unit/FilesModelTests.cpp
    unit/FileSystemTests.cpp
    unit/GraphicsAdaptersTests.cpp
    unit/GraphicsCardsTests.cpp
    unit/IconPixelsTests.cpp
    unit/IconsTests.cpp
    unit/LockScreenTests.cpp
    unit/LockWidgetsTests.cpp
    unit/MachineIconsTests.cpp
    unit/MessageWindowTests.cpp
    unit/IpcTests.cpp
    unit/JsonTests.cpp
    unit/LifecycleTests.cpp
    unit/LogTests.cpp
    unit/ModelTests.cpp
    unit/MonitorSelectorTests.cpp
    unit/PackageTests.cpp
    unit/PartsTests.cpp
    unit/PathRulesTests.cpp
    unit/PluginKeysTests.cpp
    unit/PluginManifestTests.cpp
    unit/PluginPlumbingTests.cpp
    unit/PluginShelfTests.cpp
    unit/PluginRuntimeTests.cpp
    unit/PluginTypesTests.cpp
    unit/RiceEngineTests.cpp
    unit/RiceParserTests.cpp
    unit/RiceWriterTests.cpp
    unit/SettingsModelTests.cpp
    unit/ScopeExitTests.cpp
    unit/SettingsTests.cpp
    unit/SoundArtTests.cpp
    unit/SoundsTests.cpp
    unit/StatementTests.cpp
    unit/StateDbTests.cpp
    unit/SettlingTests.cpp
    unit/SupervisorTests.cpp
    unit/SoundPlayerTests.cpp
    unit/ThemeTests.cpp
    unit/TilingTests.cpp
    unit/TrayTests.cpp
    unit/TweaksModuleTests.cpp
    unit/UpdatesTests.cpp
    unit/StudyTests.cpp
    unit/UtfTests.cpp
    unit/VideoSoundTests.cpp
    unit/VideoTests.cpp
    unit/WallpaperEngineTests.cpp
    unit/WallpaperModuleTests.cpp
    unit/WidgetSourceTests.cpp
    unit/Win32PortsTests.cpp
    unit/WinErrorTests.cpp
)
target_include_directories(rmw_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support"
                                                  # rmw's command table (CoreNeed.hpp, header only)
                                                  "${PROJECT_SOURCE_DIR}/apps/cli/src")
target_link_libraries(rmw_unit_tests PRIVATE
    rmw::bar
    rmw::audio
    rmw::base
    rmw::settings_model
    rmw::domain
    rmw::engine
    rmw::files_model
    rmw::ipc
    rmw::json
    rmw::machine
    rmw::model
    rmw::modules
    rmw::package
    rmw::platform
    rmw::plugins
    rmw::providers
    rmw::scripting
    rmw::storage
    rmw::study
    rmw::tiling
    rmw::updates
    rmw::video
    GTest::gtest
    GTest::gtest_main
    unofficial::sqlite3::sqlite3
    # Zips made the way other tools make them (deflated), for the package tests.
    libzip::zip
    # A made-up video with a tone in it (support/ToneVideo.hpp).
    WIL::WIL
    mfplat
    mfreadwrite
    mfuuid
    psapi
    d3d11
    dxguid
    # Luau's analyzer: type-checks the shipped plugin scripts against rmw.d.luau (tests only).
    unofficial::luau::Luau.Analysis
)
# The shipped plugins and their type definitions are read from the source tree.
target_compile_definitions(rmw_unit_tests PRIVATE RMW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
rmw_configure_target(rmw_unit_tests)

# A worker that leaks, hangs, crashes or exits on purpose, for the supervisor tests.
add_executable(rmw_test_worker support/TestWorker.cpp)
target_link_libraries(rmw_test_worker PRIVATE rmw::platform)
rmw_configure_target(rmw_test_worker)
add_dependencies(rmw_unit_tests rmw_test_worker)

# A tray icon the M5 Sandbox tests click (tests/system/sandbox/tray-tests.ps1).
add_executable(rmw_tray_test_app WIN32 support/TrayTestApp.cpp)
target_link_libraries(rmw_tray_test_app PRIVATE shell32 user32)
target_link_options(rmw_tray_test_app PRIVATE /ENTRY:wmainCRTStartup) # no console window: only a tray icon
rmw_configure_target(rmw_tray_test_app)
add_dependencies(rmw_unit_tests rmw_tray_test_app)

# A test video and windows that cover the desktop, for the M6 Sandbox tests (video-tests.ps1).
find_package(wil CONFIG REQUIRED)
add_executable(rmw_video_test_tool support/VideoTestTool.cpp)
target_link_libraries(rmw_video_test_tool PRIVATE WIL::WIL mf mfplat mfreadwrite mfuuid ole32 user32 gdi32)
rmw_configure_target(rmw_video_test_tool)
add_dependencies(rmw_unit_tests rmw_video_test_tool)

# A player without sound, for the bar's media widget (bar-tests.ps1).
add_executable(rmw_media_test_app WIN32 support/MediaTestApp.cpp)
target_link_libraries(rmw_media_test_app PRIVATE ole32 runtimeobject shell32 user32)
rmw_configure_target(rmw_media_test_app)
add_dependencies(rmw_unit_tests rmw_media_test_app)

# Plain app windows the M13 Sandbox tests tile (tiler-tests.ps1).
add_executable(rmw_tiler_test_app WIN32 support/TilerTestApp.cpp)
target_link_libraries(rmw_tiler_test_app PRIVATE advapi32 gdi32 shell32 user32)
rmw_configure_target(rmw_tiler_test_app)
add_dependencies(rmw_unit_tests rmw_tiler_test_app)

# NO_PRETTY_VALUES: parameterized tests keep their generated names instead of raw parameter bytes.
gtest_discover_tests(rmw_unit_tests DISCOVERY_MODE PRE_TEST NO_PRETTY_VALUES)

# The bar's drawing, without windows (needs the Slint SDK, like rmw-bar).
if(TARGET rmw_bar_ui)
    add_executable(rmw_bar_tests bar/BarUiTests.cpp bar/DeskUiTests.cpp bar/PanelTests.cpp
                                bar/ScreenUiTests.cpp bar/StartTests.cpp)
    target_link_libraries(rmw_bar_tests PRIVATE rmw_bar_ui GTest::gtest GTest::gtest_main)
    # The example plugins are compiled into a bar by the tests.
    target_compile_definitions(rmw_bar_tests PRIVATE RMW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    rmw_use_slint_runtime(rmw_bar_tests)
    rmw_configure_target(rmw_bar_tests)
    gtest_discover_tests(rmw_bar_tests DISCOVERY_MODE PRE_TEST)

    # Apart: these windows are another platform of Slint's, and a process has one.
    add_executable(rmw_built_ui_tests bar/BuiltUiTests.cpp bar/PanelUiTests.cpp)
    target_link_libraries(rmw_built_ui_tests PRIVATE rmw_bar_ui GTest::gtest GTest::gtest_main)
    rmw_use_slint_runtime(rmw_built_ui_tests)
    rmw_configure_target(rmw_built_ui_tests)
    gtest_discover_tests(rmw_built_ui_tests DISCOVERY_MODE PRE_TEST)
endif()

# The pages of the settings window at the sizes screens have: nothing cut, nothing over something else.
if(TARGET rmw_settings)
    add_executable(rmw_fit_tests settings/FitTests.cpp)
    target_include_directories(rmw_fit_tests PRIVATE support)
    target_link_libraries(rmw_fit_tests PRIVATE rmw::json rmw_settings_slint GTest::gtest GTest::gtest_main)
    target_compile_definitions(rmw_fit_tests PRIVATE RMW_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    rmw_use_slint_runtime(rmw_fit_tests)
    rmw_configure_target(rmw_fit_tests)
    gtest_discover_tests(rmw_fit_tests DISCOVERY_MODE PRE_TEST)
endif()
