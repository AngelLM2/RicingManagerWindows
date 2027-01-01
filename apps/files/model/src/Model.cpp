#include "rmw/files/Model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numeric>

namespace rmw::files
{
namespace
{

// What the accented letters of Latin-1 and Latin Extended-A are without their accents, U+00C0 to U+017F.
// '*': it stays as it is.
constexpr std::string_view kPlain = "aaaaaa*ceeeeiiii*nooooo*ouuuuy**aaaaaa*ceeeeiiii*nooooo*ouuuuy*y"
                                    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii**jjkkkllllllllll"
                                    "nnnnnnnnnoooooooo**rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
static_assert(kPlain.size() >= 0x180 - 0xC0);

wchar_t foldedLetter(wchar_t c) noexcept
{
    const auto code = static_cast<std::uint32_t>(c);
    if (code < 0x80)
    {
        return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c;
    }
    if (code >= 0xC0 && code < 0x180)
    {
        const char plain = kPlain[code - 0xC0];
        if (plain != '*')
        {
            return static_cast<wchar_t>(plain);
        }
        // Æ, Ð, Ø, Þ: only smaller.
        return code < 0xDF && code != 0xD7 ? static_cast<wchar_t>(code + 32) : c;
    }
    if ((code >= 0x391 && code <= 0x3A9) || (code >= 0x410 && code <= 0x42F))
    {
        return static_cast<wchar_t>(code + 32); // Greek, Cyrillic
    }
    return code >= 0x400 && code <= 0x40F ? static_cast<wchar_t>(code + 80) : c;
}

bool isDigit(wchar_t c) noexcept
{
    return c >= L'0' && c <= L'9';
}

// Both already folded.
int compareFolded(std::wstring_view a, std::wstring_view b) noexcept
{
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() && j < b.size())
    {
        if (isDigit(a[i]) && isDigit(b[j]))
        {
            const auto numberAt = [](std::wstring_view text, std::size_t& at) {
                while (at < text.size() && text[at] == L'0')
                {
                    ++at;
                }
                const std::size_t start = at;
                while (at < text.size() && isDigit(text[at]))
                {
                    ++at;
                }
                return text.substr(start, at - start);
            };
            const std::wstring_view one = numberAt(a, i);
            const std::wstring_view other = numberAt(b, j);
            if (one.size() != other.size())
            {
                return one.size() < other.size() ? -1 : 1;
            }
            for (std::size_t k = 0; k < one.size(); ++k)
            {
                if (one[k] != other[k])
                {
                    return one[k] < other[k] ? -1 : 1;
                }
            }
            continue;
        }
        if (a[i] != b[j])
        {
            // Letters and figures after everything else ("_notes" comes first).
            const auto rank = [](wchar_t c) { return isDigit(c) ? 1 : c >= L'a' ? 2 : 0; };
            return rank(a[i]) != rank(b[j]) ? rank(a[i]) - rank(b[j]) : a[i] < b[j] ? -1 : 1;
        }
        ++i;
        ++j;
    }
    return static_cast<int>(i < a.size()) - static_cast<int>(j < b.size());
}

bool wildcard(std::wstring_view pattern, std::wstring_view text) noexcept
{
    std::size_t p = 0;
    std::size_t t = 0;
    std::optional<std::size_t> star;
    std::size_t from = 0;
    while (t < text.size())
    {
        if (p < pattern.size() && (pattern[p] == L'?' || pattern[p] == text[t]) && pattern[p] != L'*')
        {
            ++p;
            ++t;
        }
        else if (p < pattern.size() && pattern[p] == L'*')
        {
            star = p++;
            from = t;
        }
        else if (star)
        {
            p = *star + 1;
            t = ++from;
        }
        else
        {
            return false;
        }
    }
    return pattern.find_first_not_of(L'*', p) == std::wstring_view::npos;
}

bool isSlash(wchar_t c) noexcept
{
    return c == L'\\' || c == L'/';
}

// How much of a path is its root: 3 of "C:\a", 15 of "\\server\share\a"; 0: none.
std::size_t rootLength(std::wstring_view path) noexcept
{
    const auto letter = [](wchar_t c) { return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'); };
    if (path.size() >= 2 && letter(path[0]) && path[1] == L':')
    {
        return path.size() == 2 ? 2 : isSlash(path[2]) ? 3 : 0;
    }
    if (path.size() > 2 && isSlash(path[0]) && isSlash(path[1]) && !isSlash(path[2]))
    {
        std::size_t at = 2;
        while (at < path.size() && !isSlash(path[at]))
        {
            ++at;
        }
        const std::wstring_view server = path.substr(2, at - 2);
        if (at == path.size() || server == L"?" || server == L".")
        {
            return 0; // a server alone is no folder, and \\?\ and \\.\ are ways around the rules of names
        }
        const std::size_t share = ++at;
        while (at < path.size() && !isSlash(path[at]))
        {
            ++at;
        }
        return at == share ? 0 : at;
    }
    return 0;
}

} // namespace

// ---- what a folder holds --------------------------------------------------------------------------------

std::wstring extensionOf(std::wstring_view name)
{
    const std::size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring_view::npos || dot == 0 || dot + 1 == name.size())
    {
        return {};
    }
    std::wstring extension(name.substr(dot));
    std::ranges::transform(extension, extension.begin(), foldedLetter);
    return extension;
}

Kind kindOf(std::wstring_view name, bool folder)
{
    if (folder)
    {
        return Kind::Folder;
    }
    const std::wstring extension = extensionOf(name);
    const auto isOne = [&](auto... known) { return ((extension == known) || ...); };
    if (isOne(L".jpg", L".jpeg", L".png", L".bmp", L".gif", L".webp", L".tif", L".tiff", L".heic", L".avif",
              L".jfif", L".dng", L".cr2", L".nef", L".arw"))
    {
        return Kind::Picture;
    }
    if (isOne(L".mp4", L".m4v", L".mkv", L".mov", L".avi", L".wmv", L".webm", L".mpg", L".mpeg", L".3gp",
              L".flv"))
    {
        return Kind::Video;
    }
    if (isOne(L".mp3", L".flac", L".wav", L".m4a", L".ogg", L".opus", L".wma", L".aac", L".mid"))
    {
        return Kind::Music;
    }
    if (isOne(L".pdf", L".doc", L".docx", L".odt", L".rtf", L".txt", L".md", L".xls", L".xlsx", L".ods",
              L".csv", L".ppt", L".pptx", L".odp", L".epub"))
    {
        return Kind::Document;
    }
    if (isOne(L".zip", L".7z", L".rar", L".tar", L".gz", L".xz", L".zst", L".iso", L".cab"))
    {
        return Kind::Archive;
    }
    if (isOne(L".exe", L".lnk", L".url", L".ico", L".cur", L".ani", L".msi", L".scr", L".appref-ms", L".msc"))
    {
        return Kind::Program;
    }
    return Kind::Other;
}

std::wstring folded(std::wstring_view text)
{
    std::wstring out;
    out.reserve(text.size());
    for (const wchar_t c : text)
    {
        // An accent written apart from its letter (names from a Mac).
        if (static_cast<std::uint32_t>(c) < 0x300 || static_cast<std::uint32_t>(c) > 0x36F)
        {
            out.push_back(foldedLetter(c));
        }
    }
    return out;
}

int compareNames(std::wstring_view a, std::wstring_view b)
{
    return compareFolded(folded(a), folded(b));
}

void arrange(std::vector<Entry>& entries, SortBy by, bool descending)
{
    struct Key
    {
        std::wstring name;
        std::wstring extension;
        std::size_t index = 0;
    };
    std::vector<Key> keys;
    keys.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        keys.push_back(
            {folded(entries[i].name), by == SortBy::Kind ? extensionOf(entries[i].name) : std::wstring(), i});
    }
    const auto compare = [&](const Key& a, const Key& b) -> int {
        const Entry& one = entries[a.index];
        const Entry& other = entries[b.index];
        const auto three = [](const auto& x, const auto& y) { return x < y ? -1 : y < x ? 1 : 0; };
        int order = 0;
        switch (by)
        {
        case SortBy::Name:
            break;
        case SortBy::Date:
            order = three(one.modified, other.modified);
            break;
        case SortBy::Size:
            order = three(one.size, other.size);
            break;
        case SortBy::Kind:
            order = three(a.extension, b.extension);
            break;
        }
        if (order == 0)
        {
            order = compareFolded(a.name, b.name);
            if (by != SortBy::Name)
            {
                return order; // what is the same goes by name, from a to z, both ways
            }
        }
        return descending ? -order : order;
    };
    std::ranges::stable_sort(keys, [&](const Key& a, const Key& b) {
        const bool folder = entries[a.index].folder;
        return folder != entries[b.index].folder ? folder : compare(a, b) < 0;
    });
    std::vector<Entry> sorted;
    sorted.reserve(entries.size());
    for (const Key& key : keys)
    {
        sorted.push_back(std::move(entries[key.index]));
    }
    entries = std::move(sorted);
}

Filter::Filter(std::wstring_view typed)
{
    const std::wstring text = folded(typed);
    if (text.find_first_of(L"*?") != std::wstring::npos)
    {
        const std::size_t first = text.find_first_not_of(L' ');
        m_pattern = text.substr(first, text.find_last_not_of(L' ') - first + 1);
        return;
    }
    for (std::size_t at = 0; at < text.size();)
    {
        const std::size_t start = text.find_first_not_of(L' ', at);
        if (start == std::wstring::npos)
        {
            break;
        }
        const std::size_t end = std::min(text.find(L' ', start), text.size());
        m_words.push_back(text.substr(start, end - start));
        at = end;
    }
}

bool Filter::matches(std::wstring_view name) const
{
    const std::wstring plain = folded(name);
    return m_pattern.empty() ? std::ranges::all_of(m_words,
                                                   [&](const std::wstring& word) {
                                                       return plain.find(word) != std::wstring::npos;
                                                   })
                             : wildcard(m_pattern, plain);
}

std::optional<std::size_t> jumpTo(const std::vector<Entry>& entries, std::wstring_view typed,
                                  std::size_t from)
{
    const std::wstring wanted = folded(typed);
    for (std::size_t i = 0; !wanted.empty() && i < entries.size(); ++i)
    {
        const std::size_t at = (from + i) % entries.size();
        if (folded(std::wstring_view(entries[at].name).substr(0, typed.size() + 8)).starts_with(wanted))
        {
            return at;
        }
    }
    return std::nullopt;
}

// ---- what is chosen --------------------------------------------------------------------------------------

void Selection::reset(std::size_t count)
{
    m_chosen.assign(count, false);
    m_before.clear();
    m_count = 0;
    m_current.reset();
    m_anchor.reset();
}

void Selection::grow(std::size_t count)
{
    if (count > m_chosen.size())
    {
        m_chosen.resize(count, false);
        m_before.clear();
    }
}

bool Selection::has(std::size_t index) const noexcept
{
    return index < m_chosen.size() && m_chosen[index];
}

std::vector<std::size_t> Selection::all() const
{
    std::vector<std::size_t> indices;
    indices.reserve(m_count);
    for (std::size_t i = 0; i < m_chosen.size(); ++i)
    {
        if (m_chosen[i])
        {
            indices.push_back(i);
        }
    }
    return indices;
}

void Selection::set(std::size_t index, bool chosen)
{
    if (m_chosen[index] != chosen)
    {
        m_chosen[index] = chosen;
        m_count = chosen ? m_count + 1 : m_count - 1;
    }
}

void Selection::only(std::size_t index)
{
    clear();
    set(index, true);
}

void Selection::range(std::size_t from, std::size_t to, bool keep)
{
    if (!keep)
    {
        clear();
    }
    for (std::size_t i = std::min(from, to); i <= std::max(from, to); ++i)
    {
        set(i, true);
    }
}

void Selection::click(std::size_t index, bool control, bool shift)
{
    if (index >= m_chosen.size())
    {
        return;
    }
    if (shift)
    {
        // Where it starts stays: another Shift and click goes from the same place.
        range(m_anchor.value_or(m_current.value_or(0)), index, control);
    }
    else
    {
        if (control)
        {
            set(index, !m_chosen[index]);
        }
        else
        {
            only(index);
        }
        m_anchor = index;
    }
    m_current = index;
}

void Selection::move(std::size_t index, bool control, bool shift)
{
    if (index >= m_chosen.size())
    {
        return;
    }
    if (shift)
    {
        if (!m_anchor)
        {
            m_anchor = m_current.value_or(index);
        }
        range(*m_anchor, index, false);
    }
    else if (!control)
    {
        only(index);
        m_anchor = index;
    }
    m_current = index;
}

void Selection::chooseAll()
{
    m_chosen.assign(m_chosen.size(), true);
    m_count = m_chosen.size();
}

void Selection::clear() noexcept
{
    std::fill(m_chosen.begin(), m_chosen.end(), false);
    m_count = 0;
}

void Selection::choose(const std::vector<std::size_t>& indices)
{
    clear();
    for (const std::size_t index : indices)
    {
        if (index < m_chosen.size())
        {
            set(index, true);
            m_current = index;
            m_anchor = index;
        }
    }
}

void Selection::startBand(bool control)
{
    if (!control)
    {
        clear();
    }
    m_before = m_chosen;
}

void Selection::band(const std::vector<std::size_t>& covered)
{
    if (m_before.size() != m_chosen.size())
    {
        return; // the folder changed under it
    }
    m_chosen = m_before;
    for (const std::size_t index : covered)
    {
        if (index < m_chosen.size())
        {
            m_chosen[index] = !m_before[index];
        }
    }
    m_count = static_cast<std::size_t>(std::ranges::count(m_chosen, true));
    if (!covered.empty())
    {
        m_current = covered.back();
        m_anchor = covered.front();
    }
}

// ---- where things are -------------------------------------------------------------------------------------

float Cells::total() const noexcept
{
    const std::size_t rows = (count + columns - 1) / std::max<std::size_t>(columns, 1);
    return rows == 0 ? 0.0F : (2 * top) + (static_cast<float>(rows) * height) - gap;
}

Box Cells::at(std::size_t index) const noexcept
{
    const auto column = static_cast<float>(index % columns);
    const auto row = static_cast<float>(index / columns);
    return {.x = left + (column * width),
            .y = top + (row * height),
            .width = width - gap,
            .height = height - gap};
}

std::optional<std::size_t> Cells::hit(float x, float y) const noexcept
{
    if (x < left || y < top)
    {
        return std::nullopt;
    }
    const auto column = static_cast<std::size_t>((x - left) / width);
    const auto row = static_cast<std::size_t>((y - top) / height);
    const std::size_t index = (row * columns) + column;
    if (column >= columns || index >= count)
    {
        return std::nullopt;
    }
    const Box box = at(index);
    return x < box.x + box.width && y < box.y + box.height ? std::optional(index) : std::nullopt;
}

std::vector<std::size_t> Cells::covered(const Box& band) const
{
    std::vector<std::size_t> found;
    const float bottom = band.y + band.height;
    const float right = band.x + band.width;
    if (count == 0 || bottom < top || right < left)
    {
        return found;
    }
    const auto lastRow = (count - 1) / columns;
    const auto rowAt = [&](float y) {
        return y <= top ? std::size_t{0} : std::min(lastRow, static_cast<std::size_t>((y - top) / height));
    };
    for (std::size_t row = rowAt(band.y); row <= rowAt(bottom); ++row)
    {
        for (std::size_t column = 0; column < columns && (row * columns) + column < count; ++column)
        {
            const Box box = at((row * columns) + column);
            if (box.x < right && box.x + box.width > band.x && box.y < bottom && box.y + box.height > band.y)
            {
                found.push_back((row * columns) + column);
            }
        }
    }
    return found;
}

std::pair<std::size_t, std::size_t> Cells::shown(float from, float view) const noexcept
{
    if (count == 0)
    {
        return {0, 0};
    }
    const float above = std::max(0.0F, from - top);
    const std::size_t firstRow = static_cast<std::size_t>(above / height);
    const std::size_t first = std::min(count - 1, (firstRow > 0 ? firstRow - 1 : 0) * columns);
    const auto rows = static_cast<std::size_t>(std::ceil(std::max(0.0F, view) / height)) + 3;
    return {first, std::min(count - first, rows * columns)};
}

float Cells::reveal(std::size_t index, float from, float view) const noexcept
{
    const Box box = at(index);
    const float most = std::max(0.0F, total() - view);
    if (box.y - top < from)
    {
        return std::clamp(box.y - top, 0.0F, most);
    }
    if (box.y + box.height + top > from + view)
    {
        return std::clamp(box.y + box.height + top - view, 0.0F, most);
    }
    return std::clamp(from, 0.0F, most);
}

std::size_t stepped(const Cells& cells, std::optional<std::size_t> from, Step step, std::size_t page)
{
    if (cells.count == 0)
    {
        return 0;
    }
    const std::size_t last = cells.count - 1;
    if (!from && step != Step::Last)
    {
        return 0;
    }
    const std::size_t at = std::min(from.value_or(0), last);
    const auto up = [&](std::size_t rows) {
        const std::size_t there = std::min(at / cells.columns, rows);
        return at - (there * cells.columns);
    };
    const auto down = [&](std::size_t rows) {
        const std::size_t there = std::min((last / cells.columns) - (at / cells.columns), rows);
        return std::min(last, at + (there * cells.columns));
    };
    switch (step)
    {
    case Step::Left:
        return at == 0 ? 0 : at - 1;
    case Step::Right:
        return std::min(last, at + 1);
    case Step::Up:
        return up(1);
    case Step::Down:
        return down(1);
    case Step::PageUp:
        return up(std::max<std::size_t>(1, page));
    case Step::PageDown:
        return down(std::max<std::size_t>(1, page));
    case Step::First:
        return 0;
    case Step::Last:
        return last;
    }
    return at;
}

// ---- paths
// ----------------------------------------------------------------------------------------------------

std::optional<std::wstring> plainPath(std::wstring_view text)
{
    // As it is pasted from "Copy as path".
    while (!text.empty() && (text.front() == L' ' || text.front() == L'"'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == L' ' || text.back() == L'"'))
    {
        text.remove_suffix(1);
    }
    const std::size_t root = rootLength(text);
    if (root == 0 || text.size() > kPathMaxChars)
    {
        return std::nullopt;
    }
    std::vector<std::wstring_view> parts;
    for (std::size_t at = root; at < text.size();)
    {
        std::size_t end = at;
        while (end < text.size() && !isSlash(text[end]))
        {
            ++end;
        }
        const std::wstring_view part = text.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == L".")
        {
            continue;
        }
        if (part == L"..")
        {
            if (!parts.empty())
            {
                parts.pop_back();
            }
            continue;
        }
        const auto never = [](wchar_t c) {
            return c < 32 || std::wstring_view(L":*?\"<>|").find(c) != std::wstring_view::npos;
        };
        if (part.size() > kNameMaxChars || std::ranges::any_of(part, never))
        {
            return std::nullopt;
        }
        parts.push_back(part);
    }
    std::wstring path(text.substr(0, root));
    std::ranges::replace(path, L'/', L'\\');
    if (path.size() == 2)
    {
        path += L'\\';
    }
    for (const std::wstring_view part : parts)
    {
        path = joined(path, part);
    }
    return path;
}

std::vector<Crumb> crumbsOf(std::wstring_view path)
{
    std::vector<Crumb> crumbs;
    const std::size_t root = rootLength(path);
    if (root == 0)
    {
        return crumbs;
    }
    std::wstring name(path.substr(0, root));
    if (name.size() == 3)
    {
        name.pop_back();
    }
    crumbs.push_back({std::move(name), std::wstring(path.substr(0, root))});
    for (std::size_t at = root; at < path.size();)
    {
        if (isSlash(path[at]))
        {
            ++at;
            continue;
        }
        std::size_t end = at;
        while (end < path.size() && !isSlash(path[end]))
        {
            ++end;
        }
        crumbs.push_back({std::wstring(path.substr(at, end - at)), std::wstring(path.substr(0, end))});
        at = end;
    }
    return crumbs;
}

std::optional<std::wstring> parentOf(std::wstring_view path)
{
    const auto crumbs = crumbsOf(path);
    return crumbs.size() < 2 ? std::nullopt : std::optional(crumbs[crumbs.size() - 2].path);
}

std::wstring joined(std::wstring_view folder, std::wstring_view name)
{
    std::wstring path(folder);
    if (!path.empty() && !name.empty() && !isSlash(path.back()))
    {
        path += L'\\';
    }
    return path.append(name);
}

std::wstring nameOf(std::wstring_view path)
{
    const auto crumbs = crumbsOf(path);
    return crumbs.empty() ? std::wstring(path) : crumbs.back().name;
}

// Small letters, accents kept: two names that differ by one are two names.
std::wstring pathKey(std::wstring_view path)
{
    while (path.size() > 3 && isSlash(path.back()))
    {
        path.remove_suffix(1);
    }
    std::wstring out(path);
    for (wchar_t& c : out)
    {
        const auto code = static_cast<std::uint32_t>(c);
        if (code < 0x80)
        {
            c = c == L'/' ? L'\\' : foldedLetter(c);
        }
        else if (code >= 0xC0 && code < 0xDF && code != 0xD7)
        {
            c = static_cast<wchar_t>(code + 32);
        }
    }
    return out;
}

bool samePath(std::wstring_view a, std::wstring_view b)
{
    return pathKey(a) == pathKey(b);
}

bool isInside(std::wstring_view path, std::wstring_view folder)
{
    const std::wstring inner = pathKey(path);
    std::wstring outer = pathKey(folder);
    if (inner == outer)
    {
        return true;
    }
    if (!outer.empty() && outer.back() != L'\\')
    {
        outer += L'\\';
    }
    return inner.starts_with(outer);
}

std::wstring volumeOf(std::wstring_view path)
{
    const std::size_t root = rootLength(path);
    return pathKey(path.substr(0, root == 3 ? 2 : root));
}

Trail::Trail(std::wstring first)
    : m_places{std::move(first)}
{
}

void Trail::go(std::wstring path)
{
    if (samePath(path, here()))
    {
        return;
    }
    constexpr std::size_t kMost = 200;
    m_places.resize(m_at + 1);
    if (m_places.size() >= kMost)
    {
        m_places.erase(m_places.begin());
    }
    m_places.push_back(std::move(path));
    m_at = m_places.size() - 1;
}

bool Trail::back()
{
    if (!canBack())
    {
        return false;
    }
    --m_at;
    return true;
}

bool Trail::forward()
{
    if (!canForward())
    {
        return false;
    }
    ++m_at;
    return true;
}

// ---- names and figures
// --------------------------------------------------------------------------------------------

NameProblem nameProblem(std::wstring_view name)
{
    if (name.find_first_not_of(L' ') == std::wstring_view::npos)
    {
        return NameProblem::Empty;
    }
    if (name.size() > kNameMaxChars)
    {
        return NameProblem::Long;
    }
    if (std::ranges::any_of(name, [](wchar_t c) {
            return c < 32 || std::wstring_view(L"\\/:*?\"<>|").find(c) != std::wstring_view::npos;
        }))
    {
        return NameProblem::Character;
    }
    if (name.back() == L'.' || name.back() == L' ')
    {
        return NameProblem::Ending;
    }
    const std::wstring stem = folded(name.substr(0, name.find(L'.')));
    const bool numbered = stem.size() == 4 && (stem.starts_with(L"com") || stem.starts_with(L"lpt")) &&
                          stem[3] >= L'1' && stem[3] <= L'9';
    return stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul" || numbered
               ? NameProblem::Reserved
               : NameProblem::None;
}

std::size_t stemLength(std::wstring_view name, bool folder)
{
    return folder ? name.size() : name.size() - extensionOf(name).size();
}

std::string sizeText(std::uint64_t bytes, char comma)
{
    constexpr std::array<std::string_view, 6> kUnits{"B", "KB", "MB", "GB", "TB", "PB"};
    auto value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 999.5 && unit + 1 < kUnits.size())
    {
        value /= 1024.0;
        ++unit;
    }
    std::string text = unit > 0 && value < 9.95 ? std::format("{:.1f}", value) : std::format("{:.0f}", value);
    std::ranges::replace(text, '.', comma);
    return text + " " + std::string(kUnits[unit]);
}

// ---- dropping
// ---------------------------------------------------------------------------------------------------------

Drop dropOn(const std::vector<std::wstring>& files, std::wstring_view folder, DropKeys keys,
            DropAllows allows)
{
    if (files.empty() || folder.empty())
    {
        return Drop::None;
    }
    // A folder does not go into itself.
    if (std::ranges::any_of(files, [&](const std::wstring& file) { return isInside(folder, file); }))
    {
        return Drop::None;
    }
    const bool forced = keys.control || keys.shift || keys.alt;
    Drop wanted = Drop::Copy;
    if (keys.alt || (keys.control && keys.shift))
    {
        wanted = Drop::Link;
    }
    else if (keys.shift || (!keys.control && volumeOf(files.front()) == volumeOf(folder)))
    {
        wanted = Drop::Move;
    }
    const bool there = std::ranges::all_of(files, [&](const std::wstring& file) {
        const auto parent = parentOf(file);
        return parent && samePath(*parent, folder);
    });
    if (wanted == Drop::Move && there)
    {
        return Drop::None; // it is there already
    }
    const auto may = [&](Drop drop) {
        return drop == Drop::Copy ? allows.copy : drop == Drop::Move ? allows.move : allows.link;
    };
    if (may(wanted))
    {
        return wanted;
    }
    if (forced)
    {
        return Drop::None;
    }
    return allows.copy             ? Drop::Copy
           : allows.move && !there ? Drop::Move
           : allows.link           ? Drop::Link
                                   : Drop::None;
}

} // namespace rmw::files
