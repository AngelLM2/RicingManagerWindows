#include "RiceEdits.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/settings/Model.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace rmw::barapp
{
namespace
{

struct Edit
{
    std::filesystem::path folder;
    std::function<void(domain::Rice&)> how;
};

struct Edits
{
    std::mutex mutex;
    std::condition_variable idle;
    std::deque<Edit> waiting;
    bool running = false;
};

Edits& edits()
{
    static Edits all;
    return all;
}

void apply(const Edit& edit)
{
    auto loaded = settings::loadRice(edit.folder);
    if (!loaded)
    {
        log::warn("rice: cannot change it: {}", loaded.error().toString());
        return;
    }
    edit.how(loaded->rice);
    if (auto saved = settings::saveRice(edit.folder, loaded->rice); !saved)
    {
        log::warn("rice: cannot save the change: {}", saved.error().toString());
    }
}

void run()
{
    Edits& all = edits();
    for (;;)
    {
        Edit next;
        {
            const std::scoped_lock lock(all.mutex);
            if (all.waiting.empty())
            {
                all.running = false;
                all.idle.notify_all();
                return;
            }
            next = std::move(all.waiting.front());
            all.waiting.pop_front();
        }
        try
        {
            apply(next);
        }
        catch (const std::exception& e)
        {
            log::warn("rice: {}", e.what());
        }
    }
}

} // namespace

void editRice(std::filesystem::path folder, std::function<void(domain::Rice&)> how)
{
    if (folder.empty())
    {
        log::warn("rice: nowhere to write the change (no rice is applied)");
        return;
    }
    Edits& all = edits();
    const std::scoped_lock lock(all.mutex);
    all.waiting.push_back({std::move(folder), std::move(how)});
    if (all.running)
    {
        return;
    }
    try
    {
        std::thread(&run).detach();
        all.running = true;
    }
    catch (const std::system_error& e)
    {
        log::warn("rice: no thread to write the change: {}", e.what());
    }
}

void finishRiceEdits()
{
    Edits& all = edits();
    std::unique_lock lock(all.mutex);
    all.idle.wait_for(lock, std::chrono::seconds(2), [&] { return !all.running; });
}

void ownZones(domain::BarConfig& raw, const domain::BarConfig& shown)
{
    for (const auto& [key, zone] : {std::pair{"left", &domain::BarConfig::left}, std::pair{"center", &domain::BarConfig::center},
                                    std::pair{"right", &domain::BarConfig::right}})
    {
        if ((!raw.skin.empty() || raw.style) && std::ranges::find(raw.keys, key) == raw.keys.end())
        {
            raw.*zone = shown.*zone;
            raw.keys.emplace_back(key);
        }
    }
}

} // namespace rmw::barapp
