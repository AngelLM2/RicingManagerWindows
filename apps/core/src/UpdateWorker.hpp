#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/updates/Updates.hpp"

#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>

// The part of an update that touches the internet (ADR-0031): `rmw-core --update-worker`, a process of its
// own in a Job (memory cap, no children, ended with the core). It asks GitHub which version is the latest,
// brings its setup when it is newer than this one, and checks it. The core never opens a connection: it
// reads the worker's report.
namespace rmw::core
{

// GitHub; or the system tests' server on this PC (RMW_UPDATE_SOURCE=http://127.0.0.1:<port>/, nothing else).
[[nodiscard]] updates::Source updateSource();
// <data>\updates: the setup that waits, state.json, the worker's report, the last setup's log.
[[nodiscard]] std::filesystem::path updatesFolder(const std::filesystem::path& dataDirectory);

enum class LookResult
{
    Newest, // nothing newer than this version
    Ready,  // `version` is on the disk, checked
    Later,  // the connection is paid by what it carries: another time
    Failed,
    Stopped, // asked to stop: nothing is known
};

struct Look
{
    LookResult result = LookResult::Failed;
    std::string version;
    std::string sha256;
    std::string error;
};

// Runs the worker and waits for it (its own thread: a download takes minutes). `asked`: by the person, who
// may use a paid connection for it. `downloading` is called once, when a newer version starts coming.
[[nodiscard]] Look lookInWorker(const std::filesystem::path& dataDirectory, bool asked,
                                const std::stop_token& stop, const std::function<void()>& downloading);

// The worker's side.
[[nodiscard]] int runUpdateWorker(const std::filesystem::path& dataDirectory, bool asked);

} // namespace rmw::core
