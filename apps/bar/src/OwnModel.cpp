#include "OwnModel.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Pictures.hpp"

#include <windows.h>

#include <objbase.h>

#include <utility>

namespace rmw::barapp
{

std::filesystem::path companionFolder(const std::filesystem::path& dataDirectory)
{
    return dataDirectory / L"companion";
}

Result<model::Model> readModel(const std::filesystem::path& file)
{
    const auto bytes = platform::readFileLimited(file, limits::kModelMaxBytes);
    if (!bytes)
    {
        return std::unexpected(bytes.error());
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    auto model = model::load(*bytes, [](std::span<const std::byte> picture, std::uint32_t enough) -> Result<model::Bitmap> {
        auto opened = platform::openPicture(picture, enough);
        if (!opened)
        {
            return std::unexpected(std::move(opened.error()));
        }
        return model::Bitmap{opened->width, opened->height, std::move(opened->bgra)};
    });
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return model;
}

model::Fit fitOf(const domain::BuddySettings& settings) noexcept
{
    return {settings.turn, static_cast<float>(settings.grown) / 100.0F, static_cast<float>(settings.high)};
}

} // namespace rmw::barapp
