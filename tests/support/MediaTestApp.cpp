// A player that plays nothing, for the system tests: Windows' media controls show its track, and so does the
// bar's media widget (bar-tests.ps1).
//
//   rmw_media_test_app <title> <artist> <cover file> <length, s> <position, s>
//
// Runs until it is closed or killed. Play/pause from outside changes its state, as a player's would.

#include <windows.h>

#include <shellapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include <chrono>
#include <cstdlib>
#include <span>

namespace
{

using namespace winrt::Windows::Media;

winrt::Windows::Foundation::TimeSpan seconds(const wchar_t* text)
{
    return std::chrono::seconds(std::wcstol(text, nullptr, 10));
}

int play(HINSTANCE instance, std::span<wchar_t*> args)
{
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = &DefWindowProcW;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = L"RmwMediaTestApp";
    RegisterClassW(&windowClass);
    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, windowClass.lpszClassName, L"player", WS_POPUP, 0,
                                        0, 1, 1, nullptr, nullptr, instance, nullptr);
    SystemMediaTransportControls controls{nullptr};
    winrt::check_hresult(
        winrt::get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>()
            ->GetForWindow(window, winrt::guid_of<SystemMediaTransportControls>(), winrt::put_abi(controls)));
    controls.IsEnabled(true);
    controls.IsPlayEnabled(true);
    controls.IsPauseEnabled(true);
    controls.IsNextEnabled(true);
    const auto updater = controls.DisplayUpdater();
    updater.Type(MediaPlaybackType::Music);
    updater.MusicProperties().Title(args[1]);
    updater.MusicProperties().Artist(args[2]);
    const auto file = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(args[3]).get();
    updater.Thumbnail(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(file));
    updater.Update();
    const SystemMediaTransportControlsTimelineProperties timeline;
    timeline.EndTime(seconds(args[4]));
    timeline.MaxSeekTime(seconds(args[4]));
    timeline.Position(seconds(args[5]));
    controls.UpdateTimelineProperties(timeline);
    controls.PlaybackStatus(MediaPlaybackStatus::Playing);
    controls.ButtonPressed([](const SystemMediaTransportControls& pressed,
                              const SystemMediaTransportControlsButtonPressedEventArgs& event) {
        pressed.PlaybackStatus(event.Button() == SystemMediaTransportControlsButton::Pause
                                   ? MediaPlaybackStatus::Paused
                                   : MediaPlaybackStatus::Playing);
    });
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    int count = 0;
    wchar_t** const args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args == nullptr || count != 6)
    {
        return 2;
    }
    try
    {
        winrt::init_apartment();
        return play(instance, {args, static_cast<std::size_t>(count)});
    }
    catch (const winrt::hresult_error& error)
    {
        return error.code();
    }
}
