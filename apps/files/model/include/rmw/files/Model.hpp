#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What rmw-files thinks with: the order of a folder, what is chosen in it, where each thing is in the grid,
// what a name may be, where a path leads. No Windows and no UI here: the unit tests read it as it is.
namespace rmw::files
{

// What one search brings back at most, and how many things it looks at before it stops by itself.
inline constexpr std::size_t kSearchMaxFound = 2'000;
inline constexpr std::size_t kSearchMaxSeen = 400'000;
// What one window lists of a folder.
inline constexpr std::size_t kFolderMaxEntries = 200'000;
inline constexpr std::size_t kPathMaxChars = 32'000;
inline constexpr std::size_t kNameMaxChars = 255;

// ---- what a folder holds ------------------------------------------------------------------------------

struct Entry
{
    std::wstring name;  // as it is on the disk
    std::wstring under; // found by a search: the folder it is in, from the one searched ("" there itself)
    std::uint64_t size = 0;
    std::uint64_t modified = 0; // a FILETIME
    bool folder = false;
    bool hidden = false;
    bool dressed = false; // a folder that may have an icon of its own (desktop.ini)

    friend bool operator==(const Entry&, const Entry&) = default;
};

enum class Kind : std::uint8_t
{
    Folder,
    Picture,
    Video,
    Music,
    Document,
    Archive,
    Program, // has an icon of its own: a program, a shortcut, an icon
    Other,
};
[[nodiscard]] Kind kindOf(std::wstring_view name, bool folder);
// ".png", in small letters; "" when it has none.
[[nodiscard]] std::wstring extensionOf(std::wstring_view name);

enum class SortBy : std::uint8_t
{
    Name,
    Date,
    Size,
    Kind,
};

// Small letters without accents: what names are compared and looked for by.
[[nodiscard]] std::wstring folded(std::wstring_view text);
// Below zero when `a` comes first. A number counts as one: "photo 2" before "photo 10".
[[nodiscard]] int compareNames(std::wstring_view a, std::wstring_view b);
// Folders first, whatever the order.
void arrange(std::vector<Entry>& entries, SortBy by, bool descending);

// Whether `name` answers what was typed: every word of it in the name, or its * and ? ("*.png").
class Filter
{
public:
    explicit Filter(std::wstring_view typed);
    [[nodiscard]] bool empty() const noexcept { return m_words.empty() && m_pattern.empty(); }
    [[nodiscard]] bool matches(std::wstring_view name) const;

private:
    std::vector<std::wstring> m_words;
    std::wstring m_pattern;
};

// The one the keyboard goes to when `typed` is typed: the first that starts so, from `from` on and around.
[[nodiscard]] std::optional<std::size_t> jumpTo(const std::vector<Entry>& entries, std::wstring_view typed,
                                                std::size_t from);

// ---- what is chosen ------------------------------------------------------------------------------------

class Selection
{
public:
    void reset(std::size_t count); // another folder: nothing chosen
    void grow(std::size_t count);  // more came after the others: what is chosen stays
    [[nodiscard]] std::size_t size() const noexcept { return m_chosen.size(); }
    [[nodiscard]] std::size_t count() const noexcept { return m_count; }
    [[nodiscard]] bool has(std::size_t index) const noexcept;
    [[nodiscard]] std::vector<std::size_t> all() const;
    // Where the keyboard is.
    [[nodiscard]] std::optional<std::size_t> current() const noexcept { return m_current; }

    // A click: alone; with Ctrl it is taken or left; with Shift everything from the last one clicked.
    void click(std::size_t index, bool control, bool shift);
    // The keyboard goes there; with Ctrl nothing is chosen on the way.
    void move(std::size_t index, bool control, bool shift);
    void chooseAll();
    void clear() noexcept; // the keyboard stays where it was
    void choose(const std::vector<std::size_t>& indices);

    // The rubber band: what it covers, with what was chosen before it when `control`.
    void startBand(bool control);
    void band(const std::vector<std::size_t>& covered);

private:
    void set(std::size_t index, bool chosen);
    void only(std::size_t index);
    void range(std::size_t from, std::size_t to, bool keep);

    std::vector<bool> m_chosen;
    std::vector<bool> m_before; // while the band is out
    std::size_t m_count = 0;
    std::optional<std::size_t> m_current;
    std::optional<std::size_t> m_anchor;
};

// ---- where things are ---------------------------------------------------------------------------------

struct Box
{
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
};

// The grid and the list alike: cells of one size in rows, from the top left. In logical pixels, from the
// start of what scrolls.
struct Cells
{
    std::size_t count = 0;
    std::size_t columns = 1;
    float left = 0;
    float top = 0;
    float width = 1; // of one cell, with what is between it and the next
    float height = 1;
    float gap = 0; // what of that is between

    [[nodiscard]] float total() const noexcept; // how far it scrolls
    [[nodiscard]] Box at(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<std::size_t> hit(float x, float y) const noexcept;
    [[nodiscard]] std::vector<std::size_t> covered(const Box& band) const;
    // First and how many, of those a view of `height` shows at `from`, with one row more at both ends.
    [[nodiscard]] std::pair<std::size_t, std::size_t> shown(float from, float height) const noexcept;
    // Where the view goes so that `index` is in it, moving as little as it can.
    [[nodiscard]] float reveal(std::size_t index, float from, float height) const noexcept;
};

enum class Step : std::uint8_t
{
    Left,
    Right,
    Up,
    Down,
    PageUp,
    PageDown,
    First,
    Last,
};
// Where an arrow leads; `page`: the rows a view shows.
[[nodiscard]] std::size_t stepped(const Cells& cells, std::optional<std::size_t> from, Step step,
                                  std::size_t page);

// ---- paths ---------------------------------------------------------------------------------------------

// A path somebody gave (the command line, another program, typed): a full one on a drive or a share, its "."
// and ".." worked out, without the last \. Nothing for any other (a device, a stream, a web page...).
[[nodiscard]] std::optional<std::wstring> plainPath(std::wstring_view text);

struct Crumb
{
    std::wstring name;
    std::wstring path;

    friend bool operator==(const Crumb&, const Crumb&) = default;
};
[[nodiscard]] std::vector<Crumb> crumbsOf(std::wstring_view path);
[[nodiscard]] std::optional<std::wstring> parentOf(std::wstring_view path);
[[nodiscard]] std::wstring joined(std::wstring_view folder, std::wstring_view name);
// The last part of it: "C:\a\b.txt" is "b.txt", and a drive is itself.
[[nodiscard]] std::wstring nameOf(std::wstring_view path);
// The same text for the same path, however it is written: what sets of paths are made of.
[[nodiscard]] std::wstring pathKey(std::wstring_view path);
[[nodiscard]] bool samePath(std::wstring_view a, std::wstring_view b);
// `path` is `folder` or somewhere in it.
[[nodiscard]] bool isInside(std::wstring_view path, std::wstring_view folder);
// "C:" or "\\server\share", in small letters.
[[nodiscard]] std::wstring volumeOf(std::wstring_view path);

// Back and forward. "" is the start page.
class Trail
{
public:
    explicit Trail(std::wstring first = {});
    [[nodiscard]] const std::wstring& here() const noexcept { return m_places[m_at]; }
    void go(std::wstring path); // what was forward is gone
    bool back();
    bool forward();
    [[nodiscard]] bool canBack() const noexcept { return m_at > 0; }
    [[nodiscard]] bool canForward() const noexcept { return m_at + 1 < m_places.size(); }

private:
    std::vector<std::wstring> m_places;
    std::size_t m_at = 0;
};

// ---- names and figures ------------------------------------------------------------------------------------

enum class NameProblem : std::uint8_t
{
    None,
    Empty,
    Character, // one of \ / : * ? " < > |
    Reserved,  // CON, NUL, COM1...
    Ending,    // a dot or a space at the end: Windows drops it
    Long,
};
[[nodiscard]] NameProblem nameProblem(std::wstring_view name);
// How much of the name is chosen when it is being changed: all but its extension.
[[nodiscard]] std::size_t stemLength(std::wstring_view name, bool folder);

// "3,4 MB"; `comma`: what stands between the units and the tenths.
[[nodiscard]] std::string sizeText(std::uint64_t bytes, char comma);

// ---- dropping
// ----------------------------------------------------------------------------------------------

enum class Drop : std::uint8_t
{
    None,
    Copy,
    Move,
    Link,
};
// What dropping `files` on `folder` does, as in Windows: the same drive moves, another copies; Ctrl copies,
// Shift moves, both (or Alt) make a shortcut. `may*`: what the one who gives them allows.
struct DropKeys
{
    bool control = false;
    bool shift = false;
    bool alt = false;
};
struct DropAllows
{
    bool copy = true;
    bool move = true;
    bool link = true;
};
[[nodiscard]] Drop dropOn(const std::vector<std::wstring>& files, std::wstring_view folder, DropKeys keys,
                          DropAllows allows);

} // namespace rmw::files
