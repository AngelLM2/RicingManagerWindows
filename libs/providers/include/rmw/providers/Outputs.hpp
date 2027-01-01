#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmw::providers
{

enum class OutputKind : std::uint8_t
{
    Speakers,
    Headphones,
    Screen, // by the cable of a monitor or a TV
};

// A place the sound can come out of.
struct SoundOutput
{
    std::wstring id; // Windows'
    std::string name;
    OutputKind kind = OutputKind::Speakers;
    bool current = false;

    friend bool operator==(const SoundOutput&, const SoundOutput&) = default;
};

class OutputPort
{
public:
    virtual ~OutputPort() = default;
    OutputPort() = default;
    OutputPort(const OutputPort&) = delete;
    OutputPort& operator=(const OutputPort&) = delete;
    OutputPort(OutputPort&&) = delete;
    OutputPort& operator=(OutputPort&&) = delete;

    [[nodiscard]] virtual std::vector<SoundOutput> read() = 0;
    // False: it is not done (see Outputs.cpp), and the person is better served by Windows' own page.
    virtual bool choose(const std::wstring& id) = 0;
};
// For a thread in the multithreaded apartment.
[[nodiscard]] std::unique_ptr<OutputPort> makeOutputPort();

struct OutputState
{
    std::vector<SoundOutput> outputs;
    bool refused = false; // the last one chosen was not taken

    friend bool operator==(const OutputState&, const OutputState&) = default;
};

// For a Workbench.
class OutputBrain
{
public:
    OutputBrain(std::unique_ptr<OutputPort> port, std::function<void(const OutputState&)> tell)
        : m_port(std::move(port))
        , m_tell(std::move(tell))
    {
    }

    [[nodiscard]] std::chrono::milliseconds turn()
    {
        OutputState state{m_port ? m_port->read() : std::vector<SoundOutput>{}, m_refused};
        if (!m_told || *m_told != state)
        {
            m_told = state;
            m_tell(state);
        }
        return std::chrono::milliseconds(2000);
    }
    [[nodiscard]] bool busy() const noexcept { return false; }
    void choose(const std::wstring& id) { m_refused = m_port && !m_port->choose(id); }

private:
    std::unique_ptr<OutputPort> m_port;
    std::function<void(const OutputState&)> m_tell;
    std::optional<OutputState> m_told;
    bool m_refused = false;
};

} // namespace rmw::providers
