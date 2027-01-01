#pragma once

#include "rmw/files/Model.hpp"

#include <windows.h>

#include <wil/com.h>

#include <objidl.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Files that go from one place to another by hand: the clipboard and dragging, as every Windows app speaks
// them (a list of files and what is wanted of them), so it works with Explorer both ways. On the UI's thread,
// which called OleInitialize.
namespace rmw::files
{

// What `files` are to another program: the shell's own data object of them.
[[nodiscard]] wil::com_ptr_nothrow<IDataObject> dataOf(const std::vector<std::wstring>& files);
// The files in `data`; empty: it holds something else.
[[nodiscard]] std::vector<std::wstring> filesIn(IDataObject* data);

// ---- the clipboard ----
// False when Windows did not take them (another program holds the clipboard).
bool putOnClipboard(const std::vector<std::wstring>& files, bool cut);
[[nodiscard]] bool clipboardIsOurs() noexcept; // what was put there last is still there
struct OnClipboard
{
    std::vector<std::wstring> files;
    bool cut = false;
};
[[nodiscard]] OnClipboard takeFromClipboard();
[[nodiscard]] bool clipboardHasFiles() noexcept;
// They were cut and are moved now: nothing is left to paste.
void emptyClipboard() noexcept;
bool putTextOnClipboard(const std::wstring& text);

// ---- dragging ----
// Carries them until the button goes up. Returns when it did.
void dragOut(HWND window, const std::vector<std::wstring>& files);

// What a window says of something carried over it.
struct DropPlace
{
    // Where it would fall (the folder; "": nowhere here), at a point of the screen; shows it too.
    std::function<std::wstring(POINT screen)> at;
    std::function<void()> left;
    std::function<void(std::vector<std::wstring> files, std::wstring folder, Drop what)> dropped;
};
// Until unregisterDrop(). winit's own is taken away: it hears nothing but names.
bool registerDrop(HWND window, DropPlace place);
void unregisterDrop(HWND window) noexcept;

} // namespace rmw::files
