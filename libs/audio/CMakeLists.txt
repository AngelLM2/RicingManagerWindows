# rmw::audio — the sound of a video wallpaper (3.4): read from the file with Media Foundation, played on the
# default output with WASAPI, silent while another app plays. What is mixed and who is heard is decided
# by rmw::video (no Windows there). For rmw-wallpaper, and for rmw-settings' "Hear it".

find_package(wil CONFIG REQUIRED)

rmw_add_library(audio
    SOURCES
        src/OtherApps.cpp
        src/Output.cpp
        src/SoundPlayer.cpp
        src/VideoSound.cpp
    PUBLIC_DEPS
        rmw::base
        rmw::video
    PRIVATE_DEPS
        WIL::WIL
        rmw::platform
        mfplat
        mfreadwrite
        mfuuid
        ole32
        propsys
)
