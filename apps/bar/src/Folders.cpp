#include "Folders.hpp"

#include "rmw/platform/Apps.hpp"
#include "rmw/platform/Pipe.hpp"
#include "rmw/platform/Process.hpp"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <utility>

namespace rmw::barapp::folders
{
namespace
{

constexpr std::string_view kExplorerId = "Microsoft.Windows.Explorer";

struct Choice
{
    std::mutex mutex;
    std::filesystem::path program; // empty: Windows' Explorer
    std::filesystem::path dataDirectory;
    std::atomic<bool> ours = false; // the keyboard's hook asks at every key: it never waits
};

Choice& choice()
{
    static Choice one;
    return one;
}

} // namespace

void choose(bool ours, const std::filesystem::path& dataDirectory)
{
    std::filesystem::path program;
    if (const auto self =
            ours ? platform::currentExecutable() : Result<std::filesystem::path>(std::filesystem::path());
        self && !self->empty())
    {
        program = self->parent_path() / L"rmw-files.exe";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(program, ec))
        {
            program.clear(); // not built, or taken away: a folder opens all the same
        }
    }
    const std::scoped_lock lock(choice().mutex);
    choice().ours = !program.empty();
    choice().program = std::move(program);
    choice().dataDirectory = dataDirectory;
}

bool ours() noexcept
{
    return choice().ours;
}

void open(const std::wstring& path, std::string who)
{
    std::filesystem::path program;
    std::wstring arguments;
    {
        const std::scoped_lock lock(choice().mutex);
        program = choice().program;
        arguments = L"--data-dir " + platform::quoteArgument(choice().dataDirectory.native());
    }
    const DWORD attributes =
        program.empty() || path.empty() ? FILE_ATTRIBUTE_DIRECTORY : GetFileAttributesW(path.c_str());
    if (program.empty() || attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        platform::openInBackground(path.empty() ? std::wstring(L"explorer.exe") : path, std::move(who));
        return;
    }
    if (!path.empty())
    {
        arguments += L" " + platform::quoteArgument(path);
    }
    platform::openInBackground(program.native(), std::move(who), std::move(arguments));
}

void launch(std::string id, std::string who)
{
    if (id == kExplorerId && ours())
    {
        open({}, std::move(who));
        return;
    }
    platform::launchAppInBackground(std::move(id), std::move(who));
}

} // namespace rmw::barapp::folders
