# rmw::platform — the only layer that talks to Win32/COM (docs/03 §3).

find_package(wil CONFIG REQUIRED)

rmw_add_library(platform
    SOURCES
        src/Apps.cpp
        src/Autostart.cpp
        src/Channel.cpp
        src/Console.cpp
        src/Customizers.cpp
        src/FileSystem.cpp
        src/Keyboard.cpp
        src/MessageWindow.cpp
        src/NativeTaskbar.cpp
        src/Pipe.cpp
        src/Process.cpp
        src/Supervisor.cpp
        src/ProcessHardening.cpp
        src/Settling.cpp
        src/Win32Display.cpp
        src/Win32Icons.cpp
        src/Win32LockScreen.cpp
        src/Win32Registry.cpp
        src/Win32Shell.cpp
        src/Win32ThemeApi.cpp
        src/Veil.cpp
        src/WinError.cpp
        src/WindowsVersion.cpp
    PUBLIC_DEPS
        rmw::base
        rmw::ipc
        rmw::ports
    PRIVATE_DEPS
        WIL::WIL
        advapi32
        bcrypt
        dwmapi
        gdi32
        ole32
        oleaut32
        runtimeobject
        shell32
        shlwapi
        user32
        wtsapi32
)
