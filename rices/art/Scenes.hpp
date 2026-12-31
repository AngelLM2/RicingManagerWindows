#pragma once

#include "Paint.hpp"

#include <span>
#include <string_view>

// The painted sceneries: original, painted by this code (Paint.hpp). In each there is one of our cats.
namespace rmw::paint
{

struct Scene
{
    std::string_view id; // the look it is for
    void (*paint)(Sheet& sheet);
};

[[nodiscard]] std::span<const Scene> scenes() noexcept;

void paintAeroMorning(Sheet& sheet); // SceneAero.cpp

} // namespace rmw::paint
