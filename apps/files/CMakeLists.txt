# rmw-files.exe — the person's files in the applied look: our own file explorer window (Slint with its
# software renderer, as rmw-settings). Gone when its last window closes.

# What it thinks with, without UI and without Windows: always built (the unit tests use it).
add_library(rmw_files_model STATIC model/src/Model.cpp)
add_library(rmw::files_model ALIAS rmw_files_model)
target_include_directories(rmw_files_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/model/include")
rmw_configure_target(rmw_files_model)

include(RmwSlint)
if(NOT RMW_HAVE_SLINT)
    message(STATUS "rmw-files skipped: no Slint SDK")
    return()
endif()

find_package(wil CONFIG REQUIRED)

add_executable(rmw_files WIN32
    src/main.cpp
    src/Carry.cpp
    src/Disk.cpp
    src/FilesApp.cpp
    src/FilesWindow.cpp
    src/Pictures.cpp
    src/Work.cpp
    # The settings window's own: its frame without a title bar, what it asks of Windows.
    "${PROJECT_SOURCE_DIR}/apps/settings/src/Frame.cpp"
    "${PROJECT_SOURCE_DIR}/apps/settings/src/Shell.cpp"
    # What gives free memory back to Windows, as rmw-bar does.
    "${PROJECT_SOURCE_DIR}/apps/bar/src/Trim.cpp"
    resources/files.rc
)
set_target_properties(rmw_files PROPERTIES
    OUTPUT_NAME "rmw-files"
    SLINT_EMBED_RESOURCES embed-files
    SLINT_BUNDLE_TRANSLATIONS "${CMAKE_CURRENT_SOURCE_DIR}/lang"
    SLINT_TRANSLATION_DOMAIN "rmw-files"
    SLINT_NO_DEFAULT_TRANSLATION_CONTEXT ON
)
slint_target_sources(rmw_files ui/app.slint COMPILATION_UNITS 2)
target_include_directories(rmw_files PRIVATE "${PROJECT_SOURCE_DIR}/apps/settings/src" "${PROJECT_SOURCE_DIR}/apps/bar/src")
target_link_libraries(rmw_files PRIVATE
    rmw::base
    rmw::client
    rmw::domain
    rmw::files_model
    rmw::ipc
    rmw::json
    rmw::platform
    rmw::settings_model
    Slint::Slint
    WIL::WIL
    comctl32
    comdlg32
    dwmapi
    ole32
    oleaut32
    psapi
    shell32
    shlwapi
    user32
    windowscodecs
)
# The .po files are inputs of the generated code: a change rebuilds it.
file(GLOB_RECURSE RMW_FILES_PO CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/lang/*.po")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${RMW_FILES_PO})
rmw_use_slint_runtime(rmw_files)
rmw_configure_target(rmw_files)
rmw_relax_generated_sources(rmw_files "slint_generated_")
