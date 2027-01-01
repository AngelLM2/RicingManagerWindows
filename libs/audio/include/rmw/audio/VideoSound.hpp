#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/video/Sound.hpp"

#include <filesystem>
#include <memory>

// The sound track of a video file, read with Media Foundation (the caller started it, and COM on
// this thread).
namespace rmw::audio
{

// Unsupported: the video has none.
[[nodiscard]] Result<std::unique_ptr<video::SoundSource>> openVideoSound(const std::filesystem::path& file);

// Whether it has one that Windows can play. Starts Media Foundation and COM by itself: for a worker
// thread of a program that does nothing else with them.
[[nodiscard]] Result<bool> videoHasSound(const std::filesystem::path& file);

} // namespace rmw::audio
