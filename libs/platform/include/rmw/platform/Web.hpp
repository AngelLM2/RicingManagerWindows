#pragma once

#include "rmw/base/Error.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Talking to others for the person: a service on the internet that they connected (Toggl), a program of theirs
// on this PC (Discord), and the vault of Windows where the key of the first is kept.
namespace rmw::platform
{

struct WebCall
{
    std::string method;
    std::string host; // https, its usual port
    std::string path;
    std::vector<std::string> headers; // "Name: value"
    std::string body;
};
struct WebAnswer
{
    int status = 0;    // 0: nobody answered
    bool sent = false; // the question left: it may have been heard, answer or not
    std::string body;
};
// Blocks (up to half a minute). No redirects, no cookies, nothing of who asks; `body` no longer than
// `maxBytes` (longer: as if nobody had answered).
[[nodiscard]] WebAnswer askWeb(const WebCall& call, std::size_t maxBytes);

// Windows' own vault (Credential Manager), for this person on this PC: never in a file of ours.
[[nodiscard]] Result<void> keepSecret(std::string_view name, std::string_view secret);
[[nodiscard]] std::optional<std::string> readSecret(std::string_view name); // wipe() it once used
void dropSecret(std::string_view name) noexcept;
void wipe(std::string& secret) noexcept;

// A pipe another program of this PC serves, as raw bytes. Of this thread alone.
class RawPipe
{
public:
    RawPipe() noexcept = default;
    ~RawPipe();
    RawPipe(const RawPipe&) = delete;
    RawPipe& operator=(const RawPipe&) = delete;
    RawPipe(RawPipe&& other) noexcept;
    RawPipe& operator=(RawPipe&& other) noexcept;

    // Only one served by a program of this same person, in this session.
    [[nodiscard]] static std::optional<RawPipe> open(const std::wstring& name);
    [[nodiscard]] bool write(std::string_view bytes, std::chrono::milliseconds timeout);
    // What came, maybe nothing in that time; no value: the other end went away. `wake` (an event, may be null)
    // ends the wait.
    [[nodiscard]] std::optional<std::string> read(std::chrono::milliseconds timeout, void* wake = nullptr);

private:
    void close() noexcept;
    void* m_pipe = nullptr;
    void* m_event = nullptr;
};

} // namespace rmw::platform
