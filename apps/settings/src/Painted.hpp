#pragma once

#include "rmw/domain/Color.hpp"

#include <slint.h>

#include <deque>
#include <map>
#include <memory>
#include <string_view>
#include <vector>

namespace rmw::barapp
{
class GlassPicture;
}

namespace rmw::settingsapp
{

// The pictures the window is made of, each at the very size it is drawn at. No Windows here: tools/preview
// uses it too.
class Painted
{
public:
    Painted();
    ~Painted();
    Painted(const Painted&) = delete;
    Painted& operator=(const Painted&) = delete;
    Painted(Painted&&) = delete;
    Painted& operator=(Painted&&) = delete;

    // The middle of a picture, cut to `width` x `height` with corners of `radius`. Kept while it is asked
    // for.
    // `named`: darker at its foot, where a name is written.
    [[nodiscard]] slint::Image fitted(const slint::Image& source, int width, int height, int radius,
                                      bool named = false);

    // The window's glass from now on: that wallpaper (or none) behind the look's own ground. Its number, for
    // glass().
    [[nodiscard]] int wear(const slint::Image& wallpaper, const domain::Color& ground, bool dark);
    // The one of that number; the last two are kept.
    [[nodiscard]] slint::Image glass(int width, int height, int number);

    // A drop of each material (barapp::Material) in the look's color.
    [[nodiscard]] static std::vector<slint::Image> samples(const slint::Image& wallpaper,
                                                           const domain::Color& tint, double scale);

private:
    struct Cut
    {
        slint::Image source;
        int width = 0;
        int height = 0;
        int radius = 0;
        bool named = false;
        slint::Image picture;
    };
    struct Pane
    {
        int number = 0;
        std::unique_ptr<barapp::GlassPicture> behind;
        domain::Color ground;
        bool dark = true;
        int width = 0;
        int height = 0;
        slint::Image picture;
    };

    std::deque<Cut> m_cuts; // the last ones asked for, the newest first
    std::deque<Pane> m_panes;
    int m_number = 0;
};

} // namespace rmw::settingsapp
