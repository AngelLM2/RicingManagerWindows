#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace rmw::providers
{

// The thread that `run` is given to is in COM's multithreaded apartment while it lasts, and no exception
// leaves it (the reason goes to the log, after `what`).
void startWorker(std::string what, std::function<void()> run);

// A thread of its own for what Windows may take its time to answer: the networks, the radios, the screen's
// light. It is there for as long as somebody looks (a panel is open), and everything it holds of Windows goes
// with it. The one who looks never waits for it, not even to go away.
//
// `Brain`: what runs there, made on that thread. It has
//     std::chrono::milliseconds turn(); // looks, tells who listens what it saw, and says when to look again
//     bool busy() const;                // it must finish something before it goes
template <typename Brain>
class Workbench
{
public:
    using Job = std::function<void(Brain&)>;
    // `nudge`, which the brain may keep and call from any thread, makes it look at once.
    using Maker = std::function<std::unique_ptr<Brain>(std::function<void()> nudge)>;

    Workbench(std::string what, Maker make)
        : m_shared(std::make_shared<Shared>())
    {
        startWorker(std::move(what), [shared = m_shared, make = std::move(make)] { run(shared, make); });
    }
    ~Workbench()
    {
        {
            const std::scoped_lock lock(m_shared->mutex);
            m_shared->alive = false;
        }
        m_shared->wake.notify_all();
    }
    Workbench(const Workbench&) = delete;
    Workbench& operator=(const Workbench&) = delete;
    Workbench(Workbench&&) = delete;
    Workbench& operator=(Workbench&&) = delete;

    // Of the jobs with the same name only the last is done: a slider says many.
    void ask(std::string_view name, Job job)
    {
        {
            const std::scoped_lock lock(m_shared->mutex);
            for (auto& [known, waiting] : m_shared->jobs)
            {
                if (known == name)
                {
                    waiting = std::move(job);
                    return; // it was told already
                }
            }
            m_shared->jobs.emplace_back(std::string(name), std::move(job));
        }
        m_shared->wake.notify_all();
    }

private:
    struct Shared
    {
        std::mutex mutex;
        std::condition_variable wake;
        std::vector<std::pair<std::string, Job>> jobs;
        bool nudged = false;
        bool alive = true;
    };

    static void run(const std::shared_ptr<Shared>& shared, const Maker& make)
    {
        const auto brain = make([weak = std::weak_ptr(shared)] {
            if (const auto there = weak.lock())
            {
                {
                    const std::scoped_lock lock(there->mutex);
                    there->nudged = true;
                }
                there->wake.notify_all();
            }
        });
        if (!brain)
        {
            return;
        }
        for (;;)
        {
            const std::chrono::milliseconds rest = brain->turn();
            std::vector<std::pair<std::string, Job>> jobs;
            {
                std::unique_lock lock(shared->mutex);
                shared->wake.wait_for(lock, rest, [&] {
                    return shared->nudged || !shared->jobs.empty() || (!shared->alive && !brain->busy());
                });
                shared->nudged = false;
                jobs.swap(shared->jobs);
                if (!shared->alive && jobs.empty() && !brain->busy())
                {
                    return;
                }
            }
            for (auto& [name, job] : jobs)
            {
                job(*brain);
            }
        }
    }

    std::shared_ptr<Shared> m_shared;
};

} // namespace rmw::providers
