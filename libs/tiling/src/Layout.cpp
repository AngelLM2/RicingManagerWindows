#include "rmw/tiling/Layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <utility>

namespace rmw::tiling
{

using domain::SplitNode;

namespace
{

// Dwindle stops halving below this (pixels): a window smaller than that is of no use.
constexpr std::int32_t kMinDwindleSlot = 64;

Rect inset(const Rect& rect, std::int32_t by) noexcept
{
    Rect out{rect.left + by, rect.top + by, rect.right - by, rect.bottom - by};
    if (out.width() < 1)
    {
        out.left = rect.left + (rect.width() / 2);
        out.right = out.left + 1;
    }
    if (out.height() < 1)
    {
        out.top = rect.top + (rect.height() / 2);
        out.bottom = out.top + 1;
    }
    return out;
}

// Below this, a window of unknown minimum counts as this big when minimums do not fit (pixels).
constexpr std::int32_t kUnknownMinimum = 64;
// When a cut makes room for a neighbour's minimum, a window keeps at least this (or a quarter of the room).
constexpr std::int32_t kUsefulSlot = 200;
// Pulling an edge leaves the window on the other side at least this (pixels).
constexpr std::int32_t kLeastPulled = 120;
// A window count beyond any screen's room: nobody tiles 4096 windows.
constexpr std::size_t kMostWindows = 4096;

Size minimumAt(std::span<const Size> minimums, std::size_t index) noexcept
{
    return index < minimums.size()
               ? Size{std::max(minimums[index].width, 0), std::max(minimums[index].height, 0)}
               : Size{};
}

// The largest minimum, width and height apart, of the windows from `first` to before `end`.
Size largestFrom(std::span<const Size> minimums, std::size_t first, std::size_t end) noexcept
{
    Size out;
    for (std::size_t i = first; i < end; ++i)
    {
        const Size size = minimumAt(minimums, i);
        out.width = std::max(out.width, size.width);
        out.height = std::max(out.height, size.height);
    }
    return out;
}

// One of the parts that share a length.
struct Want
{
    double weight = 1.0;
    std::int32_t need = 0; // the least it can do with; 0: not known
    bool nobody = false;   // empty room: it needs none
};

// Lengths of the parts sharing `room`: as their weights say, but none under its need when the room allows
// (the others share what is left); when the needs do not fit, in proportion to them. They add up to `room`.
std::vector<std::int32_t> shares(std::int32_t room, std::vector<Want> wants)
{
    const std::size_t count = wants.size();
    std::vector<std::int32_t> out(count, 0);
    if (count == 0)
    {
        return out;
    }
    const std::int64_t total = std::max(room, 0);
    // Beside one with a need, a window whose need is not known still keeps a useful length (never 60 px so
    // that its neighbour gets its own).
    if (std::ranges::any_of(wants, [](const Want& want) { return want.need > 0; }))
    {
        const auto useful = static_cast<std::int32_t>(
            std::min<std::int64_t>(kUsefulSlot, total / static_cast<std::int64_t>(2 * count)));
        for (Want& want : wants)
        {
            want.need = want.nobody ? 0 : std::max(want.need, useful);
        }
    }
    std::int64_t needed = 0;
    for (const Want& want : wants)
    {
        needed += want.need;
    }
    if (needed > total)
    {
        std::int64_t all = 0;
        for (const Want& want : wants)
        {
            all += want.nobody ? 0 : std::max(want.need, kUnknownMinimum);
        }
        std::int64_t before = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::int64_t upTo =
                before + (wants[i].nobody ? 0 : std::max(wants[i].need, kUnknownMinimum));
            out[i] = static_cast<std::int32_t>(((total * upTo) / all) - ((total * before) / all));
            before = upTo;
        }
        return out;
    }
    std::vector<bool> held(count, false);
    std::int64_t left = total;
    const auto weightOf = [&](std::size_t i) { return std::max(wants[i].weight, 1e-6); };
    double open = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        open += weightOf(i);
    }
    for (bool changed = true; changed;)
    {
        changed = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (!held[i] && wants[i].need > 0 &&
                static_cast<double>(left) * weightOf(i) < static_cast<double>(wants[i].need) * open)
            {
                held[i] = true;
                out[i] = wants[i].need;
                left -= wants[i].need;
                open -= weightOf(i);
                changed = true;
            }
        }
    }
    // The rounding never adds up: each ends where the weights so far say.
    double upTo = 0.0;
    std::int64_t given = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (!held[i])
        {
            upTo += weightOf(i);
            const auto end = std::min<std::int64_t>(
                std::llround(static_cast<double>(left) * std::min(upTo / std::max(open, 1e-9), 1.0)), left);
            out[i] = static_cast<std::int32_t>(std::max<std::int64_t>(end - given, 0));
            given = std::max(given, end);
        }
    }
    return out;
}

// `rect` cut in parts as long as `wants` say, side by side or one above the other. Too many for the room:
// the gaps shrink first; with less than a pixel each, the last ones share the edge.
std::vector<Rect> cut(const Rect& rect, bool sideBySide, std::int32_t gap, std::vector<Want> wants)
{
    std::vector<Rect> out;
    out.reserve(wants.size());
    const auto n = static_cast<std::int32_t>(wants.size());
    const std::int32_t length = sideBySide ? rect.width() : rect.height();
    if (n > 1)
    {
        gap = std::clamp((length - n) / (n - 1), 0, gap);
    }
    const std::int32_t end = sideBySide ? rect.right : rect.bottom;
    std::int32_t at = sideBySide ? rect.left : rect.top;
    for (const std::int32_t size : shares(std::max(length - (gap * (n - 1)), n), std::move(wants)))
    {
        Rect part = rect;
        const std::int32_t from = std::min(at, end - 1);
        const std::int32_t to = std::clamp(at + size, from + 1, end);
        (sideBySide ? part.left : part.top) = from;
        (sideBySide ? part.right : part.bottom) = to;
        out.push_back(part);
        at += size + gap;
    }
    return out;
}

// ---- the tree of an arrangement
// -----------------------------------------------------------------------------

SplitNode leafFor(std::size_t place, double weight = 1.0)
{
    SplitNode out;
    out.weight = weight;
    out.place = place;
    return out;
}

SplitNode emptyRoom(double weight)
{
    return leafFor(SplitNode::kNobody, weight);
}

SplitNode splitOf(bool sideBySide, std::vector<SplitNode> parts, double weight = 1.0)
{
    if (parts.size() == 1)
    {
        parts.front().weight = weight;
        return std::move(parts.front());
    }
    SplitNode out;
    out.weight = weight;
    out.sideBySide = sideBySide;
    out.parts = std::move(parts);
    return out;
}

// The windows from `first` to before `end`, the same room each.
SplitNode evenly(bool sideBySide, std::size_t first, std::size_t end, double weight = 1.0)
{
    std::vector<SplitNode> parts;
    parts.reserve(end - first);
    for (std::size_t i = first; i < end; ++i)
    {
        parts.push_back(leafFor(i));
    }
    return splitOf(sideBySide, std::move(parts), weight);
}

// The least room a node can do with, along the width or the height.
std::int32_t needOf(const SplitNode& node, bool width, std::int32_t gap,
                    std::span<const Size> minimums) noexcept
{
    if (node.leaf())
    {
        const Size size = minimumAt(minimums, node.place); // nobody's place has none
        return width ? size.width : size.height;
    }
    std::int64_t sum = 0;
    std::int32_t most = 0;
    for (const SplitNode& part : node.parts)
    {
        const std::int32_t need = needOf(part, width, gap, minimums);
        sum += need;
        most = std::max(most, need);
    }
    // One that keeps nothing is no reason to count the gaps.
    return node.sideBySide != width || most == 0
               ? most
               : static_cast<std::int32_t>(std::min<std::int64_t>(
                     sum +
                         (static_cast<std::int64_t>(gap) * static_cast<std::int64_t>(node.parts.size() - 1)),
                     1 << 20));
}

std::vector<Rect> partsOf(const SplitNode& node, const Rect& rect, std::int32_t gap,
                          std::span<const Size> minimums)
{
    std::vector<Want> wants;
    wants.reserve(node.parts.size());
    for (const SplitNode& part : node.parts)
    {
        wants.push_back({part.weight, needOf(part, node.sideBySide, gap, minimums),
                         part.leaf() && part.place == SplitNode::kNobody});
    }
    return cut(rect, node.sideBySide, gap, std::move(wants));
}

void put(const SplitNode& node, const Rect& rect, std::int32_t gap, std::span<const Size> minimums,
         std::vector<Rect>& out)
{
    if (node.leaf())
    {
        if (node.place < out.size())
        {
            out[node.place] = rect;
        }
        return;
    }
    const auto rects = partsOf(node, rect, gap, minimums);
    for (std::size_t i = 0; i < node.parts.size(); ++i)
    {
        put(node.parts[i], rects[i], gap, minimums, out);
    }
}

double mainShare(const LayoutOptions& options) noexcept
{
    return std::isnan(options.masterRatio) ? 0.5 : std::clamp(options.masterRatio, 0.1, 0.9);
}

SplitNode dwindle(const Rect& inner, std::size_t count, std::int32_t gap, std::span<const Size> minimums)
{
    std::vector<bool> cuts; // side by side?
    Rect rest = inner;
    while (cuts.size() + 1 < count)
    {
        const std::size_t index = cuts.size();
        const Size taken = minimumAt(minimums, index);
        const Size after = largestFrom(minimums, index + 1, count);
        // Cut the long way, unless only the other way keeps every minimum.
        const auto fits = [&](bool sideBySide) {
            return sideBySide ? taken.width + gap + after.width <= rest.width() &&
                                    std::max(taken.height, after.height) <= rest.height()
                              : taken.height + gap + after.height <= rest.height() &&
                                    std::max(taken.width, after.width) <= rest.width();
        };
        bool sideBySide = rest.width() >= rest.height();
        if (!fits(sideBySide) && fits(!sideBySide))
        {
            sideBySide = !sideBySide;
        }
        if ((sideBySide ? rest.width() : rest.height()) < (2 * kMinDwindleSlot) + gap)
        {
            break; // too small to halve again: the rest share it
        }
        rest = cut(rest, sideBySide, gap,
                   {{1.0, sideBySide ? taken.width : taken.height},
                    {1.0, sideBySide ? after.width : after.height}})
                   .back();
        cuts.push_back(sideBySide);
    }
    SplitNode out = evenly(rest.width() >= rest.height(), cuts.size(), count);
    for (std::size_t i = cuts.size(); i-- > 0;)
    {
        out = splitOf(cuts[i], {leafFor(i), std::move(out)});
        out.weight = 1.0;
    }
    return out;
}

// In how many rows windows of the same size look best: full rows when they are not too thin or too flat.
std::size_t rowsFor(const Rect& inner, std::size_t count) noexcept
{
    const double shape = static_cast<double>(inner.width()) / inner.height();
    const auto cell = [&](std::size_t rows) {
        const auto columns = static_cast<double>((count + rows - 1) / rows);
        return shape * static_cast<double>(rows) / columns;
    };
    const auto off = [&](std::size_t rows) { return std::abs(std::log(cell(rows) / 1.25)); };
    std::size_t best = 0;
    for (std::size_t rows = 1; rows <= count; ++rows)
    {
        if (count % rows == 0 && cell(rows) > 0.5 && cell(rows) < 3.0 && (best == 0 || off(rows) < off(best)))
        {
            best = rows;
        }
    }
    if (best != 0)
    {
        return best;
    }
    best = 1;
    for (std::size_t rows = 2; rows <= count; ++rows)
    {
        if (off(rows) < off(best))
        {
            best = rows;
        }
    }
    return best;
}

// Every window the same size; a last row with fewer of them has them in the middle.
SplitNode grid(const Rect& inner, std::size_t count, std::int32_t gap)
{
    const std::size_t rows = rowsFor(inner, count);
    const std::size_t columns = (count + rows - 1) / rows;
    const auto spaces = static_cast<std::int32_t>(columns - 1);
    const double cell =
        std::max(static_cast<double>(inner.width() - (gap * spaces)) / static_cast<double>(columns), 1.0);
    std::vector<SplitNode> lines;
    for (std::size_t first = 0; first < count; first += columns)
    {
        const std::size_t end = std::min(first + columns, count);
        const auto here = static_cast<double>(end - first);
        const double side = (inner.width() - (gap * (here + 1.0)) - (cell * here)) / 2.0;
        if (end - first == columns || side < 1.0)
        {
            lines.push_back(evenly(true, first, end));
            continue;
        }
        std::vector<SplitNode> line{emptyRoom(side)};
        for (std::size_t i = first; i < end; ++i)
        {
            line.push_back(leafFor(i, cell));
        }
        line.push_back(emptyRoom(side));
        lines.push_back(splitOf(true, std::move(line)));
    }
    return splitOf(false, std::move(lines));
}

// The first in the middle, the others in turns at its right and its left.
SplitNode centered(std::size_t count, double main)
{
    if (count < 3)
    {
        return count == 1 ? leafFor(0) : splitOf(true, {leafFor(0, main), leafFor(1, 1.0 - main)});
    }
    main = std::clamp(main, 0.3, 0.8);
    std::vector<SplitNode> left;
    std::vector<SplitNode> right;
    for (std::size_t i = 1; i < count; ++i)
    {
        (i % 2 == 1 ? left : right).push_back(leafFor(i));
    }
    return splitOf(true, {splitOf(false, std::move(left), (1.0 - main) / 2.0), leafFor(0, main),
                          splitOf(false, std::move(right), (1.0 - main) / 2.0)});
}

// Takes the window's place out; true when nothing is left of the node.
bool take(SplitNode& node, std::size_t place)
{
    if (node.leaf())
    {
        return node.place == place;
    }
    std::erase_if(node.parts, [place](SplitNode& part) { return take(part, place); });
    if (domain::placesOf(node) == 0)
    {
        return true; // only empty room, or nothing
    }
    if (node.parts.size() == 1)
    {
        SplitNode only = std::move(node.parts.front());
        only.weight = node.weight;
        node = std::move(only);
    }
    return false;
}

void renumberPast(SplitNode& node, std::size_t gone) noexcept
{
    if (node.leaf())
    {
        if (node.place != SplitNode::kNobody && node.place > gone)
        {
            --node.place;
        }
        return;
    }
    for (SplitNode& part : node.parts)
    {
        renumberPast(part, gone);
    }
}

// `added` beside `target`, which gives it half of its room.
bool insertBeside(SplitNode& node, std::size_t target, std::size_t added, Direction side)
{
    const bool sideBySide = side == Direction::Left || side == Direction::Right;
    const bool before = side == Direction::Left || side == Direction::Up;
    if (node.leaf())
    {
        if (node.place != target)
        {
            return false;
        }
        const double weight = node.weight;
        SplitNode was = leafFor(target);
        SplitNode comes = leafFor(added);
        std::vector<SplitNode> parts;
        parts.push_back(before ? std::move(comes) : std::move(was));
        parts.push_back(before ? std::move(was) : std::move(comes));
        node = splitOf(sideBySide, std::move(parts), weight);
        return true;
    }
    for (std::size_t i = 0; i < node.parts.size(); ++i)
    {
        if (node.sideBySide == sideBySide && node.parts[i].leaf() && node.parts[i].place == target)
        {
            const double half = node.parts[i].weight / 2.0;
            node.parts[i].weight = half;
            node.parts.insert(node.parts.begin() + static_cast<std::ptrdiff_t>(before ? i : i + 1),
                              leafFor(added, half));
            return true;
        }
        if (insertBeside(node.parts[i], target, added, side))
        {
            return true;
        }
    }
    return false;
}

// The way down to a place: each node's part, from the root.
bool wayTo(const SplitNode& node, std::size_t place, std::vector<std::size_t>& way)
{
    if (node.leaf())
    {
        return node.place == place;
    }
    for (std::size_t i = 0; i < node.parts.size(); ++i)
    {
        way.push_back(i);
        if (wayTo(node.parts[i], place, way))
        {
            return true;
        }
        way.pop_back();
    }
    return false;
}

// The place with the most room, cut in two for one more.
void cutLargest(SplitNode& splits, const Rect& inner, std::int32_t gap, std::size_t added)
{
    std::vector<Rect> rects(added);
    put(splits, inner, gap, {}, rects);
    std::size_t largest = 0;
    const auto room = [&](std::size_t i) {
        return static_cast<std::int64_t>(rects[i].width()) * rects[i].height();
    };
    for (std::size_t i = 1; i < rects.size(); ++i)
    {
        largest = room(i) > room(largest) ? i : largest;
    }
    insertBeside(splits, largest, added,
                 rects[largest].width() >= rects[largest].height() ? Direction::Right : Direction::Down);
}

void collectCuts(const SplitNode& node, const Rect& rect, std::vector<Cut>& out)
{
    if (node.leaf())
    {
        return;
    }
    const auto rects = partsOf(node, rect, 0, {});
    for (std::size_t i = 0; i < node.parts.size(); ++i)
    {
        if (i + 1 < node.parts.size())
        {
            // The last place in the part touches the line, whatever the part is cut into.
            const SplitNode* last = &node.parts[i];
            while (!last->leaf())
            {
                last = &last->parts.back();
            }
            Rect line = rects[i];
            (node.sideBySide ? line.left : line.top) = node.sideBySide ? line.right : line.bottom;
            out.push_back({line, node.sideBySide, last->place});
        }
        collectCuts(node.parts[i], rects[i], out);
    }
}

// The places the person drew, for as many windows as there are.
SplitNode ownFor(const SplitNode& drawn, const Rect& inner, std::size_t count, std::int32_t gap)
{
    SplitNode out = drawn;
    std::size_t places = domain::placesOf(out);
    while (places > count)
    {
        take(out, --places); // the last ones wait for more windows; the others share their room
    }
    while (places < count)
    {
        cutLargest(out, inner, gap, places++);
    }
    return out;
}

std::int64_t middleX(const Rect& r) noexcept
{
    return (static_cast<std::int64_t>(r.left) + r.right) / 2;
}

std::int64_t middleY(const Rect& r) noexcept
{
    return (static_cast<std::int64_t>(r.top) + r.bottom) / 2;
}

} // namespace

LayoutKind nextLayout(LayoutKind layout) noexcept
{
    constexpr std::array kInTurn = {LayoutKind::Dwindle,   LayoutKind::Grid, LayoutKind::MasterStack,
                                    LayoutKind::Center,    LayoutKind::Top,  LayoutKind::Columns,
                                    LayoutKind::Accordion, LayoutKind::Rows, LayoutKind::Own,
                                    LayoutKind::Monocle};
    const auto now = std::ranges::find(kInTurn, layout);
    return now == kInTurn.end() || std::next(now) == kInTurn.end() ? kInTurn.front() : *std::next(now);
}

SplitNode splitsOf(LayoutKind layout, const Rect& area, std::size_t count, const LayoutOptions& options,
                   std::span<const Size> minimums)
{
    const Rect inner = inset(area, std::max(options.outerGap, 0));
    const std::int32_t gap = std::max(options.innerGap, 0);
    if (count <= 1)
    {
        return leafFor(0);
    }
    const double main = mainShare(options);
    switch (layout)
    {
    case LayoutKind::Dwindle:
        return dwindle(inner, count, gap, minimums);
    case LayoutKind::Grid:
        return grid(inner, count, gap);
    case LayoutKind::Rows:
        return evenly(false, 0, count);
    case LayoutKind::MasterStack:
        return splitOf(true, {leafFor(0, main), evenly(false, 1, count, 1.0 - main)});
    case LayoutKind::Center:
        return centered(count, main);
    case LayoutKind::Top:
        return splitOf(false, {leafFor(0, main), evenly(true, 1, count, 1.0 - main)});
    case LayoutKind::Accordion: {
        SplitNode out = evenly(true, 0, count);
        const std::size_t open = std::min(options.focused, count - 1);
        const double wide = std::clamp(main, 0.4, 0.85);
        for (SplitNode& part : out.parts)
        {
            part.weight = part.place == open ? wide : (1.0 - wide) / static_cast<double>(count - 1);
        }
        return out;
    }
    case LayoutKind::Own:
        return ownFor(options.own != nullptr ? *options.own : domain::defaultOwnSplits(), inner, count, gap);
    case LayoutKind::Columns:
    case LayoutKind::Monocle:
    case LayoutKind::Floating:
        break;
    }
    return evenly(true, 0, count);
}

std::vector<Rect> arrange(const SplitNode& splits, const Rect& area, std::size_t count,
                          const LayoutOptions& options, std::span<const Size> minimums)
{
    if (count == 0 || count > kMostWindows || area.empty())
    {
        return {};
    }
    const Rect inner = inset(area, std::max(options.outerGap, 0));
    std::vector<Rect> out(count, inner);
    put(splits, inner, std::max(options.innerGap, 0), minimums, out);
    return out;
}

std::vector<Rect> arrange(LayoutKind layout, const Rect& area, std::size_t count,
                          const LayoutOptions& options, std::span<const Size> minimums)
{
    if (count == 0 || count > kMostWindows || layout == LayoutKind::Floating || area.empty())
    {
        return {};
    }
    if (layout == LayoutKind::Monocle)
    {
        return std::vector<Rect>(count, inset(area, std::max(options.outerGap, 0)));
    }
    return arrange(splitsOf(layout, area, count, options, minimums), area, count, options, minimums);
}

bool pull(SplitNode& splits, const Rect& area, const LayoutOptions& options, std::span<const Size> minimums,
          std::size_t place, Direction edge, std::int32_t by)
{
    std::vector<std::size_t> way;
    if (by == 0 || area.empty() || !wayTo(splits, place, way))
    {
        return false;
    }
    const std::int32_t gap = std::max(options.innerGap, 0);
    const bool sideBySide = edge == Direction::Left || edge == Direction::Right;
    const bool before = edge == Direction::Left || edge == Direction::Up;
    // The nearest cut that way with something on the other side of that edge.
    struct Found
    {
        SplitNode* node = nullptr;
        std::size_t part = 0;
        std::vector<Rect> rects;
    };
    Found found;
    SplitNode* node = &splits;
    Rect rect = inset(area, std::max(options.outerGap, 0));
    for (const std::size_t part : way)
    {
        auto rects = partsOf(*node, rect, gap, minimums);
        rect = rects[part];
        SplitNode* const next = &node->parts[part];
        if (node->sideBySide == sideBySide && (before ? part > 0 : part + 1 < node->parts.size()))
        {
            found = {node, part, std::move(rects)};
        }
        node = next;
    }
    if (found.node == nullptr)
    {
        return false; // the edge of the screen
    }
    const std::size_t other = before ? found.part - 1 : found.part + 1;
    const auto length = [&](std::size_t i) {
        return sideBySide ? found.rects[i].width() : found.rects[i].height();
    };
    const auto least = [&](std::size_t i) {
        const SplitNode& part = found.node->parts[i];
        const bool nobody = part.leaf() && part.place == SplitNode::kNobody;
        const std::int32_t need =
            std::max(needOf(part, sideBySide, gap, minimums), nobody ? 1 : kLeastPulled);
        return std::min(need, length(i)); // one that is smaller already stays as it is
    };
    const std::int32_t grows =
        std::clamp(by, least(found.part) - length(found.part), length(other) - least(other));
    if (grows == 0)
    {
        return false;
    }
    for (std::size_t i = 0; i < found.node->parts.size(); ++i)
    {
        found.node->parts[i].weight = length(i) + (i == found.part ? grows : i == other ? -grows : 0);
    }
    return true;
}

bool dock(SplitNode& splits, std::size_t moved, std::size_t target, Direction side)
{
    std::vector<std::size_t> way;
    if (moved == target || !wayTo(splits, target, way))
    {
        return false;
    }
    take(splits, moved);
    return insertBeside(splits, target, moved, side);
}

void dropPlace(SplitNode& splits, std::size_t place)
{
    take(splits, place);
    renumberPast(splits, place);
}

bool addPlace(SplitNode& splits, LayoutKind layout, const Rect& area)
{
    const std::size_t added = domain::placesOf(splits);
    const auto append = [added](SplitNode& row, bool sideBySide) {
        if (row.leaf() || row.sideBySide != sideBySide)
        {
            const double weight = std::exchange(row.weight, 1.0);
            row = splitOf(sideBySide, {std::move(row), leafFor(added)}, weight);
            return;
        }
        double all = 0.0;
        for (const SplitNode& part : row.parts)
        {
            all += part.weight;
        }
        row.parts.push_back(leafFor(added, all / static_cast<double>(row.parts.size())));
    };
    switch (layout)
    {
    case LayoutKind::Columns:
        append(splits, true);
        return true;
    case LayoutKind::Rows:
        append(splits, false);
        return true;
    case LayoutKind::MasterStack:
    case LayoutKind::Top: {
        const bool beside = layout == LayoutKind::MasterStack;
        if (splits.leaf() || splits.sideBySide != beside || splits.parts.size() != 2)
        {
            break;
        }
        append(splits.parts.back(), !beside);
        return true;
    }
    case LayoutKind::Dwindle:
        break;
    default:
        return false; // these have a shape of their own for every number of windows
    }
    // The newest one gives half of its room to the one that comes.
    const auto rects = arrange(splits, area, added, LayoutOptions{});
    if (rects.empty())
    {
        return false;
    }
    return insertBeside(splits, added - 1, added,
                        rects.back().width() >= rects.back().height() ? Direction::Right : Direction::Down);
}

bool cutPlace(SplitNode& splits, std::size_t place, bool sideBySide)
{
    return insertBeside(splits, place, domain::placesOf(splits),
                        sideBySide ? Direction::Right : Direction::Down);
}

std::vector<Cut> cutsOf(const SplitNode& splits, const Rect& area)
{
    std::vector<Cut> out;
    collectCuts(splits, area, out);
    return out;
}

Rect landing(const Rect& slot, std::int32_t x, std::int32_t y, std::optional<Direction>& side) noexcept
{
    // The middle of a window trades places with it; nearer to an edge, the window goes on that side.
    const double across = slot.width() > 0 ? static_cast<double>(x - slot.left) / slot.width() : 0.5;
    const double down = slot.height() > 0 ? static_cast<double>(y - slot.top) / slot.height() : 0.5;
    const std::array<std::pair<Direction, double>, 4> edges = {{{Direction::Left, across},
                                                                {Direction::Right, 1.0 - across},
                                                                {Direction::Up, down},
                                                                {Direction::Down, 1.0 - down}}};
    const auto nearest = std::ranges::min_element(edges, {}, &std::pair<Direction, double>::second);
    Rect out = slot;
    if (nearest->second > 0.28)
    {
        side.reset();
        return out;
    }
    side = nearest->first;
    switch (*side)
    {
    case Direction::Left:
        out.right = slot.left + (slot.width() / 2);
        break;
    case Direction::Right:
        out.left = slot.right - (slot.width() / 2);
        break;
    case Direction::Up:
        out.bottom = slot.top + (slot.height() / 2);
        break;
    case Direction::Down:
        out.top = slot.bottom - (slot.height() / 2);
        break;
    }
    return out;
}

bool resized(const Rect& before, const Rect& after, std::int32_t slack) noexcept
{
    const auto stayed = [slack](std::int32_t a, std::int32_t b) { return std::abs(a - b) <= slack; };
    if (stayed(before.width(), after.width()) && stayed(before.height(), after.height()))
    {
        return false;
    }
    return (stayed(before.left, after.left) || stayed(before.right, after.right)) &&
           (stayed(before.top, after.top) || stayed(before.bottom, after.bottom));
}

Rect fitted(const Rect& slot, const Size& minimum, const Rect& area) noexcept
{
    const std::int32_t width = std::max(slot.width(), minimum.width);
    const std::int32_t height = std::max(slot.height(), minimum.height);
    if (width == slot.width() && height == slot.height())
    {
        return slot;
    }
    Rect out;
    out.left = area.width() > width ? std::clamp(slot.left, area.left, area.right - width) : area.left;
    out.top = area.height() > height ? std::clamp(slot.top, area.top, area.bottom - height) : area.top;
    out.right = out.left + width;
    out.bottom = out.top + height;
    return out;
}

Rect slideFrame(const Rect& from, const Rect& to, double t) noexcept
{
    if (!(t < 1.0)) // NaN too
    {
        return to;
    }
    const double rest = 1.0 - std::max(t, 0.0);
    const double eased = 1.0 - (rest * rest * rest * rest); // ease-out: fast at once, then settling
    const auto mix = [eased](std::int32_t a, std::int32_t b) {
        return static_cast<std::int32_t>(std::lround(a + ((static_cast<double>(b) - a) * eased)));
    };
    return {mix(from.left, to.left), mix(from.top, to.top), mix(from.right, to.right),
            mix(from.bottom, to.bottom)};
}

std::optional<std::size_t> neighbor(std::span<const Rect> rects, std::size_t from,
                                    Direction direction) noexcept
{
    if (from >= rects.size())
    {
        return std::nullopt;
    }
    const Rect& origin = rects[from];
    std::optional<std::size_t> best;
    std::int64_t bestAlong = std::numeric_limits<std::int64_t>::max();
    std::int64_t bestAcross = std::numeric_limits<std::int64_t>::max();
    for (std::size_t i = 0; i < rects.size(); ++i)
    {
        if (i == from || rects[i] == origin) // Monocle: the same place is no neighbor
        {
            continue;
        }
        const Rect& other = rects[i];
        std::int64_t along = 0;
        std::int64_t across = 0;
        bool thatWay = false;
        switch (direction)
        {
        case Direction::Left:
            along = static_cast<std::int64_t>(origin.left) - other.right;
            across = std::abs(middleY(other) - middleY(origin));
            thatWay = middleX(other) < middleX(origin);
            break;
        case Direction::Right:
            along = static_cast<std::int64_t>(other.left) - origin.right;
            across = std::abs(middleY(other) - middleY(origin));
            thatWay = middleX(other) > middleX(origin);
            break;
        case Direction::Up:
            along = static_cast<std::int64_t>(origin.top) - other.bottom;
            across = std::abs(middleX(other) - middleX(origin));
            thatWay = middleY(other) < middleY(origin);
            break;
        case Direction::Down:
            along = static_cast<std::int64_t>(other.top) - origin.bottom;
            across = std::abs(middleX(other) - middleX(origin));
            thatWay = middleY(other) > middleY(origin);
            break;
        }
        if (!thatWay)
        {
            continue;
        }
        along = std::max<std::int64_t>(along, 0);
        if (along < bestAlong || (along == bestAlong && across < bestAcross))
        {
            best = i;
            bestAlong = along;
            bestAcross = across;
        }
    }
    return best;
}

} // namespace rmw::tiling
