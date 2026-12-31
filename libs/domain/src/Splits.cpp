#include "rmw/domain/Splits.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <utility>

namespace rmw::domain
{
namespace
{

constexpr int kMaxDepth = 8;
constexpr std::size_t kMaxTextBytes = 512;

class Reader
{
public:
    explicit Reader(std::string_view text) noexcept
        : m_text(text)
    {
    }

    Result<SplitNode> read()
    {
        auto all = list(0);
        if (!all)
        {
            return all;
        }
        skip();
        if (m_at != m_text.size())
        {
            return wrong();
        }
        return all;
    }

private:
    // One thing after the other, all with the same sign between them. One alone is itself.
    Result<SplitNode> list(int depth)
    {
        if (depth > kMaxDepth)
        {
            return fail(ErrorCode::InvalidData, "it is cut too many times, one inside the other");
        }
        SplitNode node;
        char sign = 0;
        while (true)
        {
            auto one = item(depth);
            if (!one)
            {
                return one;
            }
            node.parts.push_back(std::move(*one));
            skip();
            const char next = m_at < m_text.size() ? m_text[m_at] : '\0';
            if (next != '|' && next != '-')
            {
                break;
            }
            if (sign != 0 && next != sign)
            {
                return fail(ErrorCode::InvalidData, "| and - are in the same row: put one of them in ( )");
            }
            sign = next;
            ++m_at;
        }
        node.sideBySide = sign != '-';
        if (node.parts.size() == 1)
        {
            SplitNode only = std::move(node.parts.front());
            only.weight = 1.0;
            return only;
        }
        return node;
    }

    Result<SplitNode> item(int depth)
    {
        skip();
        SplitNode node;
        const char* const from = m_text.data() + m_at;
        const char* const end = m_text.data() + m_text.size();
        const auto [stop, error] = std::from_chars(from, end, node.weight, std::chars_format::fixed);
        if (error != std::errc{} || !std::isfinite(node.weight) || node.weight < 1.0 || node.weight > 100.0)
        {
            return fail(ErrorCode::InvalidData, "a share is a number from 1 to 100");
        }
        m_at += static_cast<std::size_t>(stop - from);
        skip();
        if (m_at < m_text.size() && m_text[m_at] == '(')
        {
            ++m_at;
            auto inside = list(depth + 1);
            if (!inside)
            {
                return inside;
            }
            skip();
            if (m_at >= m_text.size() || m_text[m_at] != ')')
            {
                return fail(ErrorCode::InvalidData, "a ( has no )");
            }
            ++m_at;
            inside->weight = node.weight;
            return inside;
        }
        if (m_places == kMaxSplitPlaces)
        {
            return fail(ErrorCode::InvalidData, std::format("more than {} places", kMaxSplitPlaces));
        }
        node.place = m_places++;
        return node;
    }

    void skip() noexcept
    {
        while (m_at < m_text.size() && m_text[m_at] == ' ')
        {
            ++m_at;
        }
    }

    static Result<SplitNode> wrong()
    {
        return fail(ErrorCode::InvalidData, "write it like \"60 | 40(50 - 50)\"");
    }

    std::string_view m_text;
    std::size_t m_at = 0;
    std::size_t m_places = 0;
};

// Its share of `total`, in hundredths, without a needless ".0".
std::string shareText(double weight, double total)
{
    const double share = total > 0.0 ? std::clamp(weight / total * 100.0, 1.0, 100.0) : 1.0;
    std::string text = std::format("{:.1f}", share);
    if (text.ends_with(".0"))
    {
        text.resize(text.size() - 2);
    }
    return text;
}

void write(const SplitNode& node, std::string& out)
{
    double total = 0.0;
    for (const SplitNode& part : node.parts)
    {
        total += part.weight;
    }
    bool first = true;
    for (const SplitNode& part : node.parts)
    {
        if (!std::exchange(first, false))
        {
            out += node.sideBySide ? " | " : " - ";
        }
        out += shareText(part.weight, total);
        if (!part.leaf())
        {
            out += '(';
            write(part, out);
            out += ')';
        }
    }
}

} // namespace

Result<SplitNode> splitsFromText(std::string_view text)
{
    if (text.size() > kMaxTextBytes)
    {
        return fail(ErrorCode::InvalidData, "too long");
    }
    return Reader(text).read();
}

std::string toString(const SplitNode& splits)
{
    if (splits.leaf())
    {
        return "100";
    }
    std::string out;
    write(splits, out);
    return out;
}

std::size_t placesOf(const SplitNode& splits) noexcept
{
    if (splits.leaf())
    {
        return splits.place == SplitNode::kNobody ? 0 : 1;
    }
    std::size_t count = 0;
    for (const SplitNode& part : splits.parts)
    {
        count += placesOf(part);
    }
    return count;
}

} // namespace rmw::domain
