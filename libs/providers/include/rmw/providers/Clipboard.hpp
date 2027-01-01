#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace rmw::providers
{

// A longer text is not told of: nobody reads it in a list, and it would be copied around in memory.
inline constexpr std::size_t kClipboardTextMaxBytes = 48u << 10;

// The text that is copied, each time something is copied: from when it is made, never what was there before.
// What the one who copied marked as not to be kept (password managers do, with
// "ExcludeClipboardContentFromMonitorProcessing", "CanIncludeInClipboardHistory" at 0 or "Clipboard Viewer
// Ignore") is not read at all. Nothing of it is written anywhere, the log included. On a thread of its own:
// another program may hold the clipboard for a while.
class ClipboardWatcher
{
public:
    // `copied` runs on that thread; once more, maybe, while the watcher is being destroyed.
    explicit ClipboardWatcher(std::function<void(std::string)> copied);
    ~ClipboardWatcher();
    ClipboardWatcher(const ClipboardWatcher&) = delete;
    ClipboardWatcher& operator=(const ClipboardWatcher&) = delete;
    ClipboardWatcher(ClipboardWatcher&&) = delete;
    ClipboardWatcher& operator=(ClipboardWatcher&&) = delete;

    // Puts a text there, as if it had been copied (and is told of it like of any other).
    void put(std::string text);

    struct Shared;

private:
    std::shared_ptr<Shared> m_shared;
};

} // namespace rmw::providers
