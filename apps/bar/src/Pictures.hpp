#pragma once

#include "rmw/providers/Windows.hpp"

#include <slint.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Pictures made for the exact place they are drawn in: Slint's renderer scales by the nearest pixel and does
// not cut them to round corners.
namespace rmw::barapp
{

// The middle of the picture with the proportions of `width` x `height`, at that size.
[[nodiscard]] providers::IconPixels cropped(const providers::IconPixels& picture, int width, int height);
// Its corners cut round, `radius` pixels.
void roundCorners(providers::IconPixels& picture, double radius);

// The moon as it is at that age (Almanac.hpp), `side` pixels: its seas, and the shadow over them.
[[nodiscard]] providers::IconPixels moonPicture(int side, double age);

// The middle of a picture file, upright, as large as it takes to cover `width` x `height`: three bytes a
// pixel (blue, green, red). Empty when it cannot be read. Not on the UI thread; COM is there already.
[[nodiscard]] std::vector<std::uint8_t> coverPicture(const std::wstring& file, int width, int height);

// Reads a picture file and hands it to `done` on the UI thread, cropped to `width` x `height`; empty when it
// cannot be read. On a thread of its own: a photo of 40 megapixels takes its time.
void loadPicture(std::wstring file, int width, int height, std::function<void(providers::IconPixels)> done);

} // namespace rmw::barapp
