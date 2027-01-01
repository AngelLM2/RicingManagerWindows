#pragma once

#include "rmw/json/Json.hpp"
#include "rmw/model/Model.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The container: a .glb's two parts, and numbers taken out of them. Everything asked of it is checked against
// what is there. The first thing found wrong is remembered and everything after it gives nothing: who reads
// asks once, at the end of each part (`trouble`).
namespace rmw::model
{

[[nodiscard]] Error errorOf(Problem problem, std::string_view detail);

class Glb
{
public:
    [[nodiscard]] static Result<Glb> open(std::span<const std::byte> file);

    void bad(Problem problem, std::string_view detail);
    [[nodiscard]] bool good() const noexcept { return m_problem == Problem::None; }
    [[nodiscard]] Error trouble() const { return errorOf(m_problem, m_detail); }

    [[nodiscard]] const json::Json& json() const noexcept { return m_json; }
    // How many there are of "meshes", "nodes"...; more than `most` is too much.
    [[nodiscard]] std::size_t count(std::string_view list, std::size_t most);
    // One of them; null, and bad, when it is not there.
    [[nodiscard]] const json::Json* item(std::string_view list, std::optional<std::size_t> index);
    // A whole number, zero or more. Absent: nullopt. Anything else: bad.
    [[nodiscard]] std::optional<std::size_t> index(const json::Json& object, std::string_view key);
    [[nodiscard]] float number(const json::Json& object, std::string_view key, float otherwise);
    // `into.size()` numbers; absent: as they were.
    bool numbers(const json::Json& object, std::string_view key, std::span<float> into);

    // The numbers of an accessor, `parts` to each element; integers that stand for fractions become them.
    [[nodiscard]] std::vector<float> floats(std::size_t accessor,
                                            std::initializer_list<std::string_view> types, std::size_t most);
    [[nodiscard]] std::vector<std::uint32_t> integers(std::size_t accessor, std::string_view type,
                                                      std::size_t most);
    [[nodiscard]] std::size_t elements(std::size_t accessor); // how many it says it has
    [[nodiscard]] std::string type(std::size_t accessor);
    // The bytes of a view: a picture.
    [[nodiscard]] std::span<const std::byte> view(std::size_t index);

private:
    struct Access
    {
        const std::byte* first = nullptr;
        std::size_t count = 0;
        std::size_t stride = 0;
        std::size_t parts = 0;
        std::int64_t kind = 0; // of its numbers
        bool fractions = false;
    };
    [[nodiscard]] Access access(std::size_t accessor, std::size_t most);

    json::Json m_json;
    std::span<const std::byte> m_bytes;
    Problem m_problem = Problem::None;
    std::string m_detail;
};

// An object's member when it is there and is of the right type; null otherwise.
[[nodiscard]] const json::Json* objectIn(const json::Json& object, std::string_view key);
[[nodiscard]] const json::Json* arrayIn(const json::Json& object, std::string_view key);

} // namespace rmw::model
