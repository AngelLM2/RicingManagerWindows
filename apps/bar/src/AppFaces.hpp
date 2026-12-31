#pragma once

#include "Widgets.hpp"

#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmw::barapp
{

// An app's own icon, at the exact sizes it is drawn at (the renderer scales by the nearest pixel). Asked of
// the Shell for each size on a thread of its own, the first time it is wanted: until the answer comes there
// is nothing to draw, and AppFaces tells when it did.
class AppPicture
{
public:
    // `window`: one of the app's, for the icon of an app the Shell has none for; may be nullptr.
    AppPicture(std::wstring key, std::wstring identity, void* window);
    // One we have already.
    explicit AppPicture(providers::IconPixels pixels);

    // `side` physical pixels; `masked`: in one color, for Slint to dye. Empty: not here yet, or there is
    // none.
    [[nodiscard]] slint::Image at(int side, bool masked);
    // It was asked for at that size, and there is none.
    [[nodiscard]] bool missing(int side) const;

private:
    friend class AppFaces;

    std::wstring m_key;
    std::wstring m_identity;
    void* m_window = nullptr;
    std::map<int, std::optional<providers::IconPixels>> m_pixels; // no value: on its way
    std::map<std::pair<int, bool>, slint::Image> m_drawn;
};

// An app as the bar shows it.
struct AppFace
{
    std::string name;      // "Terminal": what the user calls it, never its path or its window's title
    std::string_view line; // a line icon of ours (AppLook.hpp); "": none
    std::shared_ptr<AppPicture> picture;
    bool given = false; // the rice's own picture for it: shown as the rice drew it
};

// The apps' faces, asked of the Shell once each. UI thread; the asking is not: a drive that sleeps, or a
// folder on the network, would hold the bar for seconds.
class AppFaces
{
public:
    static AppFaces& instance();

    // `identity`: providers::appIdentity's, or an id as `rmw apps` lists it; `window`: one of its windows, or
    // nullptr. What is known now; the name may change once the Shell says it (onChanged). Two apps never show
    // the same line icon: the second one shows its own.
    [[nodiscard]] std::shared_ptr<const AppFace> of(const std::wstring& identity, void* window);
    // Asked again (the rice's program icons changed).
    void forget();
    // Called when a name or a picture came.
    void setOnChanged(std::function<void()> changed) { m_changed = std::move(changed); }

    // How many physical pixels an app's icon takes in a tile of this bar (RmwTile's `drawn`).
    [[nodiscard]] static int sideIn(const Instance& bar);
    // And a cover (RmwMedia's `side`).
    [[nodiscard]] static int coverSideIn(const Instance& bar);
    // A row's "name", "line", "icon" and "mask"; `color`: the app's own icon as it is.
    static void show(slint::interpreter::Struct& row, const AppFace& face, bool color, int side);

private:
    friend class AppPicture;
    struct Loader;
    struct Answer
    {
        std::wstring key;
        std::string name;
        int side = 0; // 0: only the name was asked
        providers::IconPixels pixels;
    };

    AppFaces() = default;
    void ask(const std::wstring& key, const std::wstring& identity, void* window, int side);
    void answered(Answer answer);

    std::map<std::wstring, std::shared_ptr<AppFace>> m_faces; // by comparableAppId
    std::map<std::string_view, std::wstring> m_lines;         // which app shows which line icon
    std::function<void()> m_changed;
    bool m_telling = false;
    std::shared_ptr<Loader> m_loader;
};

} // namespace rmw::barapp
