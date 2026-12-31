#pragma once

#include "Widgets.hpp"

#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmw::barapp
{

// An app's own icon, asked of the Shell when it is first shown (most of the bar's are line icons) and handed
// out at the exact size it is drawn: the renderer scales by the nearest pixel.
class AppPicture
{
public:
    explicit AppPicture(std::wstring identity);
    explicit AppPicture(providers::IconPixels pixels);

    [[nodiscard]] bool empty();
    // `side` physical pixels; `masked`: in one color, for Slint to dye.
    [[nodiscard]] slint::Image at(int side, bool masked);

private:
    const providers::IconPixels& pixels();

    std::wstring m_identity;
    std::optional<providers::IconPixels> m_pixels;
    std::map<std::pair<int, bool>, slint::Image> m_drawn;
};

// An app as the bar shows it.
struct AppFace
{
    std::string name;      // "Terminal": what the user calls it, never its path or its window's title
    std::string_view line; // a line icon of ours (AppLook.hpp); "": its own
    std::shared_ptr<AppPicture> picture; // may be empty, or null
    bool given = false;                  // the rice's own picture for it: shown as the rice drew it
};

// The apps' faces, asked of the Shell once each. UI thread.
class AppFaces
{
public:
    static AppFaces& instance();

    // `identity`: providers::appIdentity's, or an id as `rmw apps` lists it; `window`: one of its windows, or
    // nullptr. Two apps never show the same line icon: the second one shows its own.
    [[nodiscard]] AppFace of(const std::wstring& identity, void* window);
    // Asked again (the rice's program icons changed).
    void forget();

    // How many physical pixels an app's icon takes in a tile of this bar (RmwTile's `drawn`).
    [[nodiscard]] static int sideIn(const Instance& bar);
    // And a cover (RmwMedia's `side`).
    [[nodiscard]] static int coverSideIn(const Instance& bar);
    // A row's "name", "line", "icon" and "mask"; `color`: the app's own icon as it is.
    static void show(slint::interpreter::Struct& row, const AppFace& face, bool color, int side);

private:
    AppFaces() = default;

    std::map<std::wstring, AppFace> m_faces;          // by comparableAppId
    std::map<std::string_view, std::wstring> m_lines; // which app shows which line icon
};

} // namespace rmw::barapp
