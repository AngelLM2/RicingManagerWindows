#include "AppFaces.hpp"

#include "AppLook.hpp"
#include "DockWidget.hpp"

#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr int kPictureSize = 72; // asked of the Shell: more than a tile's icon takes at 300%
constexpr std::size_t kFacesKept = 256;

// A console of its own (not a tab in Terminal): programs that have no icon mostly are one.
bool isConsole(void* window)
{
    std::array<wchar_t, 32> name{};
    return window != nullptr &&
           GetClassNameW(static_cast<HWND>(window), name.data(), static_cast<int>(name.size())) != 0 &&
           std::wstring_view(name.data()) == L"ConsoleWindowClass";
}

// As the bar's root works out bar-size (libs/bar/src/Source.cpp).
double tileOf(const Instance& bar)
{
    const auto thickness = bar->get_property("bar-thickness");
    return std::clamp((thickness ? thickness->to_number().value_or(0.0) : 0.0) - 10.0, 20.0, 40.0);
}

int pixelsIn(const Instance& bar, double length)
{
    return static_cast<int>(std::lround(length * bar->window().scale_factor()));
}

} // namespace

AppPicture::AppPicture(std::wstring identity)
    : m_identity(std::move(identity))
{
}

AppPicture::AppPicture(providers::IconPixels pixels)
    : m_pixels(std::move(pixels))
{
}

const providers::IconPixels& AppPicture::pixels()
{
    if (!m_pixels)
    {
        m_pixels = providers::appIconPixels(m_identity, kPictureSize);
    }
    return *m_pixels;
}

bool AppPicture::empty()
{
    return pixels().empty();
}

slint::Image AppPicture::at(int side, bool masked)
{
    const auto key = std::pair(side, masked);
    if (const auto known = m_drawn.find(key); known != m_drawn.end())
    {
        return known->second;
    }
    const providers::IconPixels& source = pixels();
    const slint::Image image =
        imageFromPixels(providers::shrinkPixels(masked ? oneColor(source) : source, std::max(side, 8)));
    return m_drawn.emplace(key, image).first->second;
}

AppFaces& AppFaces::instance()
{
    static AppFaces faces;
    return faces;
}

AppFace AppFaces::of(const std::wstring& identity, void* window)
{
    const std::wstring key = comparableAppId(identity);
    if (const auto known = m_faces.find(key); known != m_faces.end() && !key.empty())
    {
        return known->second;
    }
    AppFace face;
    face.name = tidyAppName(providers::appName(identity, window));
    if (key.empty())
    {
        return face; // nobody knows whose window it is: not kept
    }
    face.given = providers::hasAppIconFile(identity);
    face.picture = std::make_shared<AppPicture>(identity);
    const auto slash = identity.find_last_of(L"\\/");
    const std::string program =
        window != nullptr ? providers::windowApp(window)
                          : utf16To8Lossy(identity.substr(slash == std::wstring::npos ? 0 : slash + 1));
    if (face.given)
    {
        // the rice's word is the last one
    }
    else if (const std::string_view line = lineIconOf(program, identity); !line.empty())
    {
        // The first app with it keeps it, also after its last window closes: icons do not swap.
        if (m_lines.emplace(line, key).first->second == key || face.picture->empty())
        {
            face.line = line;
        }
    }
    else if (isConsole(window))
    {
        face.line = "term"; // each has its name
    }
    if (m_faces.size() >= kFacesKept)
    {
        m_faces.clear();
    }
    return m_faces.emplace(key, std::move(face)).first->second;
}

void AppFaces::forget()
{
    m_faces.clear();
    m_lines.clear();
}

int AppFaces::sideIn(const Instance& bar)
{
    const double tile = tileOf(bar);
    return pixelsIn(bar, tile * (tile < 26.0 ? 0.78 : 0.62));
}

int AppFaces::coverSideIn(const Instance& bar)
{
    return pixelsIn(bar, tileOf(bar) - 4.0);
}

void AppFaces::show(slint::interpreter::Struct& row, const AppFace& face, bool color, int side)
{
    const bool asItIs = (color || face.given) && face.picture && !face.picture->empty();
    const bool masked = !asItIs && face.line.empty() && face.picture && !face.picture->empty();
    const std::string_view line = asItIs || masked    ? std::string_view()
                                  : face.line.empty() ? "window"
                                                      : face.line;
    row.set_field("name", Value(slint::SharedString(face.name)));
    row.set_field("line", Value(slint::SharedString(line)));
    row.set_field("icon", Value(asItIs || masked ? face.picture->at(side, masked) : slint::Image()));
    row.set_field("mask", Value(masked));
}

} // namespace rmw::barapp
