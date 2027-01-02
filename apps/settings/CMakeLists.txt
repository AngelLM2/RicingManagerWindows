# rmw-settings.exe — the settings and gallery of Mira (docs/history/04 M7, docs/history/07, ADR-0007):
# Slint with its software renderer, a client of rmw-core, gone when its window closes.

# What it does with files and the rice model, without UI: always built (the unit tests use it).
add_library(rmw_settings_model STATIC model/src/Model.cpp model/src/PluginShelf.cpp model/src/Theme.cpp model/src/WallpaperEngine.cpp)
add_library(rmw::settings_model ALIAS rmw_settings_model)
target_include_directories(rmw_settings_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/model/include")
target_link_libraries(rmw_settings_model PUBLIC rmw::base rmw::domain rmw::ports PRIVATE rmw::json rmw::platform)
rmw_configure_target(rmw_settings_model)

include(RmwSlint)
if(NOT RMW_HAVE_SLINT)
    message(STATUS "rmw-settings skipped: no Slint SDK")
    return()
endif()

find_package(wil CONFIG REQUIRED)

add_executable(rmw_settings WIN32
    src/main.cpp
    src/Extras.cpp
    src/Frame.cpp
    src/OwnBuddy.cpp
    "${PROJECT_SOURCE_DIR}/apps/bar/src/OwnModel.cpp"
    src/Painted.cpp
    src/PluginsPage.cpp
    src/SettingsApp.cpp
    src/Shell.cpp
    src/StudyPage.cpp
    src/Thumbnails.cpp
    # The cities the weather widgets look up, as rmw-bar does.
    ${PROJECT_SOURCE_DIR}/apps/bar/src/Http.cpp
    ${PROJECT_SOURCE_DIR}/apps/bar/src/Weather.cpp
    ${PROJECT_SOURCE_DIR}/apps/bar/src/WeatherClient.cpp
    ${PROJECT_SOURCE_DIR}/apps/resources/app.rc
)
set_target_properties(rmw_settings PROPERTIES
    OUTPUT_NAME "rmw-settings"
    # pt-BR (and any other language) from lang/<language>/LC_MESSAGES/rmw-settings.po, built in.
    # The fonts and the icons too, as they are: the SVGs stay sharp at every scale.
    SLINT_EMBED_RESOURCES embed-files
    SLINT_BUNDLE_TRANSLATIONS "${CMAKE_CURRENT_SOURCE_DIR}/lang"
    SLINT_TRANSLATION_DOMAIN "rmw-settings"
    SLINT_NO_DEFAULT_TRANSLATION_CONTEXT ON
)
# In parts, compiled side by side: as one file it alone took longer than everything else.
slint_target_sources(rmw_settings ui/app.slint COMPILATION_UNITS 4)
target_include_directories(rmw_settings PRIVATE "${PROJECT_SOURCE_DIR}/apps/bar/src")
target_link_libraries(rmw_settings PRIVATE
    rmw::audio
    rmw::bar
    rmw::base
    rmw::client
    rmw::domain
    rmw::ipc
    rmw::json
    rmw::model
    rmw::package
    rmw::platform
    rmw::plugins
    rmw::providers
    rmw::settings_model
    rmw::study
    rmw::tiling
    rmw::updates
    rmw::video
    Slint::Slint
    WIL::WIL
    comdlg32
    dwmapi
    mfplat
    ole32
    oleaut32
    psapi
    shell32
    shlwapi
    user32
    winhttp
    winmm
    windowscodecs
)
# The .po files are inputs of the generated code: a change rebuilds it.
file(GLOB_RECURSE RMW_SETTINGS_PO CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lang/*.po")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${RMW_SETTINGS_PO})
rmw_use_slint_runtime(rmw_settings)
rmw_configure_target(rmw_settings)
# The pet and the materials as rmw-bar draws them, for their pictures here.
rmw_add_pixels(rmw_settings
    SOURCES
        "${PROJECT_SOURCE_DIR}/apps/bar/src/Glass.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/Material.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/Panel.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/Pet.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/PetCat.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/PetFriend.cpp"
        "${PROJECT_SOURCE_DIR}/apps/bar/src/Pictures.cpp"
    DEPS
        rmw::bar
        rmw::base
        rmw::domain
        rmw::providers
        Slint::Slint
)
rmw_relax_generated_sources(rmw_settings "slint_generated_")

# Slint for the tests of these pages (an imported target is known only where it was found).
add_library(rmw_settings_slint INTERFACE)
target_link_libraries(rmw_settings_slint INTERFACE Slint::Slint)
