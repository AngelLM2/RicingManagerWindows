#include "Glb.hpp"

#include "rmw/base/Limits.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <utility>

namespace rmw::model
{
namespace
{

using json::Json;

constexpr std::uint32_t kMagic = 0x46546C67U;    // "glTF"
constexpr std::uint32_t kJsonPart = 0x4E4F534AU; // "JSON"
constexpr std::uint32_t kBytesPart = 0x004E4942U;

constexpr std::int64_t kByte = 5120;
constexpr std::int64_t kUnsignedByte = 5121;
constexpr std::int64_t kShort = 5122;
constexpr std::int64_t kUnsignedShort = 5123;
constexpr std::int64_t kUnsignedInt = 5125;
constexpr std::int64_t kFloat = 5126;

// (The format is little-endian, and so is every machine this runs on.)
template <class T>
T read(const std::byte* from) noexcept
{
    T value{};
    std::memcpy(&value, from, sizeof(T));
    return value;
}

std::size_t sizeOf(std::int64_t kind) noexcept
{
    switch (kind)
    {
    case kByte:
    case kUnsignedByte:
        return 1;
    case kShort:
    case kUnsignedShort:
        return 2;
    case kUnsignedInt:
    case kFloat:
        return 4;
    default:
        return 0;
    }
}

std::size_t partsOf(std::string_view type) noexcept
{
    return type == "SCALAR" ? 1
           : type == "VEC2" ? 2
           : type == "VEC3" ? 3
           : type == "VEC4" ? 4
           : type == "MAT4" ? 16
                            : 0;
}

} // namespace

Error errorOf(Problem problem, std::string_view detail)
{
    ErrorCode code = ErrorCode::InvalidData;
    switch (problem)
    {
    case Problem::TooBig:
    case Problem::TooMuch:
        code = ErrorCode::LimitExceeded;
        break;
    case Problem::OldVersion:
    case Problem::Outside:
    case Problem::Compressed:
    case Problem::Textures:
    case Problem::Sparse:
    case Problem::Needs:
        code = ErrorCode::Unsupported;
        break;
    case Problem::None:
    case Problem::NotAModel:
    case Problem::Damaged:
    case Problem::Nothing:
        break;
    }
    std::string words(wordsOf(problem, false));
    if (!detail.empty())
    {
        words += std::format(" ({})", detail);
    }
    return {code, std::move(words), static_cast<std::int64_t>(problem)};
}

const Json* objectIn(const Json& object, std::string_view key)
{
    if (!object.is_object())
    {
        return nullptr;
    }
    const auto it = object.find(key);
    return it != object.end() && it->is_object() ? &*it : nullptr;
}

const Json* arrayIn(const Json& object, std::string_view key)
{
    if (!object.is_object())
    {
        return nullptr;
    }
    const auto it = object.find(key);
    return it != object.end() && it->is_array() ? &*it : nullptr;
}

Result<Glb> Glb::open(std::span<const std::byte> file)
{
    const auto no = [](Problem problem, std::string_view detail) {
        return std::unexpected(errorOf(problem, detail));
    };
    if (file.size() > limits::kModelMaxBytes)
    {
        return no(Problem::TooBig, {});
    }
    if (file.size() < 12 || read<std::uint32_t>(file.data()) != kMagic)
    {
        return no(Problem::NotAModel, {});
    }
    if (const auto version = read<std::uint32_t>(file.data() + 4); version != 2)
    {
        return no(Problem::OldVersion, std::format("glTF {}", version));
    }
    const std::size_t length = read<std::uint32_t>(file.data() + 8);
    if (length < 20 || length > file.size())
    {
        return no(Problem::Damaged, "its length");
    }
    Glb glb;
    std::string_view text;
    std::size_t at = 12;
    for (std::size_t part = 0; at < length; ++part)
    {
        if (length - at < 8)
        {
            return no(Problem::Damaged, "a part's header");
        }
        const std::size_t size = read<std::uint32_t>(file.data() + at);
        const auto kind = read<std::uint32_t>(file.data() + at + 4);
        at += 8;
        if (size > length - at)
        {
            return no(Problem::Damaged, "a part's length");
        }
        const auto bytes = file.subspan(at, size);
        if (part == 0)
        {
            if (kind != kJsonPart)
            {
                return no(Problem::Damaged, "its first part");
            }
            text = {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
        }
        else if (part == 1 && kind == kBytesPart)
        {
            glb.m_bytes = bytes;
        }
        at += size;
        at += std::min<std::size_t>((4 - (size % 4)) % 4, length - at);
    }
    auto parsed = json::parse(text, {.maxBytes = limits::kModelJsonMaxBytes,
                                     .maxDepth = limits::kJsonMaxDepth,
                                     .maxElements = limits::kModelJsonMaxElements});
    if (!parsed)
    {
        return no(parsed.error().code() == ErrorCode::LimitExceeded ? Problem::TooMuch : Problem::Damaged,
                  parsed.error().message());
    }
    glb.m_json = std::move(*parsed);
    if (!glb.m_json.is_object())
    {
        return no(Problem::Damaged, "its description");
    }
    return glb;
}

void Glb::bad(Problem problem, std::string_view detail)
{
    if (m_problem == Problem::None)
    {
        m_problem = problem;
        m_detail = detail;
    }
}

std::size_t Glb::count(std::string_view list, std::size_t most)
{
    const auto it = m_json.find(list);
    if (it == m_json.end())
    {
        return 0;
    }
    if (!it->is_array())
    {
        bad(Problem::Damaged, list);
        return 0;
    }
    if (it->size() > most)
    {
        bad(Problem::TooMuch, std::format("{} {}", it->size(), list));
        return 0;
    }
    return it->size();
}

const Json* Glb::item(std::string_view list, std::optional<std::size_t> index)
{
    const Json* all = arrayIn(m_json, list);
    if (all == nullptr || !index || *index >= all->size() || !(*all)[*index].is_object())
    {
        bad(Problem::Damaged, std::format("one of its {}", list));
        return nullptr;
    }
    return &(*all)[*index];
}

std::optional<std::size_t> Glb::index(const Json& object, std::string_view key)
{
    if (!object.is_object())
    {
        return std::nullopt;
    }
    const auto it = object.find(key);
    if (it == object.end())
    {
        return std::nullopt;
    }
    // (Nothing in a file of ours is as far as 2^32.)
    if (!it->is_number_integer() || (!it->is_number_unsigned() && it->get<std::int64_t>() < 0) ||
        it->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
    {
        bad(Problem::Damaged, key);
        return std::nullopt;
    }
    return static_cast<std::size_t>(it->get<std::uint64_t>());
}

float Glb::number(const Json& object, std::string_view key, float otherwise)
{
    std::array<float, 1> one{otherwise};
    if (object.is_object())
    {
        if (const auto it = object.find(key); it != object.end())
        {
            const double value =
                it->is_number() ? it->get<double>() : std::numeric_limits<double>::infinity();
            if (!(std::abs(value) <= 1e30))
            {
                bad(Problem::Damaged, key);
                return otherwise;
            }
            one[0] = static_cast<float>(value);
        }
    }
    return one[0];
}

bool Glb::numbers(const Json& object, std::string_view key, std::span<float> into)
{
    if (!object.is_object() || !object.contains(key))
    {
        return false;
    }
    const Json* list = arrayIn(object, key);
    if (list == nullptr || list->size() != into.size())
    {
        bad(Problem::Damaged, key);
        return false;
    }
    for (std::size_t i = 0; i < into.size(); ++i)
    {
        const Json& one = (*list)[i];
        const double value = one.is_number() ? one.get<double>() : std::numeric_limits<double>::infinity();
        if (!(std::abs(value) <= 1e30))
        {
            bad(Problem::Damaged, key);
            return false;
        }
        into[i] = static_cast<float>(value);
    }
    return true;
}

std::size_t Glb::elements(std::size_t accessor)
{
    const Json* one = item("accessors", accessor);
    return one != nullptr ? index(*one, "count").value_or(0) : 0;
}

std::string Glb::type(std::size_t accessor)
{
    const Json* one = item("accessors", accessor);
    return one != nullptr ? json::stringOr(*one, "type", "") : std::string();
}

std::span<const std::byte> Glb::view(std::size_t which)
{
    const Json* one = item("bufferViews", which);
    if (one == nullptr)
    {
        return {};
    }
    if (const Json* more = objectIn(*one, "extensions");
        more != nullptr &&
        (more->contains("EXT_meshopt_compression") || more->contains("KHR_meshopt_compression")))
    {
        bad(Problem::Compressed, "meshopt");
        return {};
    }
    const auto number = index(*one, "buffer");
    const Json* buffer = item("buffers", number);
    if (buffer == nullptr)
    {
        return {};
    }
    if (*number != 0 || buffer->contains("uri"))
    {
        bad(Problem::Outside, {});
        return {};
    }
    const std::size_t whole = index(*buffer, "byteLength").value_or(0);
    const std::size_t from = index(*one, "byteOffset").value_or(0);
    const std::size_t size = index(*one, "byteLength").value_or(0);
    if (!good())
    {
        return {};
    }
    // (Each is below 2^32, and a size here has 64 bits.)
    if (size == 0 || whole > m_bytes.size() || from + size > whole)
    {
        bad(Problem::Damaged, "a part of it is missing");
        return {};
    }
    return m_bytes.subspan(from, size);
}

Glb::Access Glb::access(std::size_t accessor, std::size_t most)
{
    const Json* one = item("accessors", accessor);
    if (one == nullptr)
    {
        return {};
    }
    if (one->contains("sparse"))
    {
        bad(Problem::Sparse, {});
        return {};
    }
    Access a;
    a.kind = json::intOr(*one, "componentType", 0);
    a.parts = partsOf(json::stringOr(*one, "type", ""));
    a.fractions = json::boolOr(*one, "normalized", false);
    a.count = index(*one, "count").value_or(0);
    const std::size_t size = sizeOf(a.kind) * a.parts;
    const auto which = index(*one, "bufferView");
    const std::size_t from = index(*one, "byteOffset").value_or(0);
    if (!good())
    {
        return {};
    }
    if (size == 0 || a.count == 0 || !which)
    {
        bad(Problem::Damaged, "a list of numbers");
        return {};
    }
    if (a.count > most)
    {
        bad(Problem::TooMuch, std::format("{} numbers in a list", a.count));
        return {};
    }
    const auto bytes = view(*which);
    const Json* seen = item("bufferViews", *which);
    if (!good() || seen == nullptr)
    {
        return {};
    }
    const auto stride = index(*seen, "byteStride");
    if (!good())
    {
        return {};
    }
    a.stride = stride.value_or(size);
    if (a.stride < size || a.stride > 252)
    {
        bad(Problem::Damaged, "byteStride");
        return {};
    }
    if (from + ((a.count - 1) * a.stride) + size > bytes.size())
    {
        bad(Problem::Damaged, "a list of numbers is cut short");
        return {};
    }
    a.first = bytes.data() + from;
    return a;
}

std::vector<float> Glb::floats(std::size_t accessor, std::initializer_list<std::string_view> types,
                               std::size_t most)
{
    if (std::ranges::find(types, type(accessor)) == types.end())
    {
        bad(Problem::Damaged, "a list of the wrong type");
        return {};
    }
    const Access a = access(accessor, most);
    if (a.first == nullptr)
    {
        return {};
    }
    if (a.kind == kUnsignedInt || (a.parts == 16 && a.kind != kFloat))
    {
        bad(Problem::Damaged, "a list of the wrong type");
        return {};
    }
    const auto one = [&a](const std::byte* from) -> float {
        switch (a.kind)
        {
        case kByte: {
            const auto value = static_cast<float>(read<std::int8_t>(from));
            return a.fractions ? std::max(value / 127.0F, -1.0F) : value;
        }
        case kUnsignedByte: {
            const auto value = static_cast<float>(read<std::uint8_t>(from));
            return a.fractions ? value / 255.0F : value;
        }
        case kShort: {
            const auto value = static_cast<float>(read<std::int16_t>(from));
            return a.fractions ? std::max(value / 32767.0F, -1.0F) : value;
        }
        case kUnsignedShort: {
            const auto value = static_cast<float>(read<std::uint16_t>(from));
            return a.fractions ? value / 65535.0F : value;
        }
        default:
            return read<float>(from);
        }
    };
    const std::size_t step = sizeOf(a.kind);
    std::vector<float> values(a.count * a.parts);
    for (std::size_t i = 0; i < a.count; ++i)
    {
        const std::byte* from = a.first + (i * a.stride);
        for (std::size_t k = 0; k < a.parts; ++k)
        {
            const float value = one(from + (k * step));
            if (!(std::abs(value) <= 1e30F))
            {
                bad(Problem::Damaged, "something that is not a number");
                return {};
            }
            values[(i * a.parts) + k] = value;
        }
    }
    return values;
}

std::vector<std::uint32_t> Glb::integers(std::size_t accessor, std::string_view wanted, std::size_t most)
{
    if (type(accessor) != wanted)
    {
        bad(Problem::Damaged, "a list of the wrong type");
        return {};
    }
    const Access a = access(accessor, most);
    if (a.first == nullptr)
    {
        return {};
    }
    if (a.kind != kUnsignedByte && a.kind != kUnsignedShort && a.kind != kUnsignedInt)
    {
        bad(Problem::Damaged, "a list of the wrong type");
        return {};
    }
    const std::size_t step = sizeOf(a.kind);
    std::vector<std::uint32_t> values(a.count * a.parts);
    for (std::size_t i = 0; i < a.count; ++i)
    {
        for (std::size_t k = 0; k < a.parts; ++k)
        {
            const std::byte* from = a.first + (i * a.stride) + (k * step);
            values[(i * a.parts) + k] = a.kind == kUnsignedByte    ? read<std::uint8_t>(from)
                                        : a.kind == kUnsignedShort ? read<std::uint16_t>(from)
                                                                   : read<std::uint32_t>(from);
        }
    }
    return values;
}

} // namespace rmw::model
