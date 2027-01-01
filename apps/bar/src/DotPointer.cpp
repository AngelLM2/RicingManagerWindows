#include "DotPointer.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <system_error>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

// Their numbers, as winuser.h has them for who defines OEMRESOURCE.
constexpr DWORD kArrow = 32512;
constexpr DWORD kWait = 32514;
constexpr DWORD kHand = 32649;
constexpr DWORD kArrowWaits = 32650;

// Of its picture, for that scale.
int sideOf(double scale) noexcept
{
    return std::clamp(static_cast<int>(std::lround(32.0 * scale)), 32, 128);
}

// A dot in `color` with a white edge, or, over what opens with a click, in a ring.
HCURSOR dot(double scale, domain::Color color, bool ring)
{
    const int side = sideOf(scale);
    const double middle = side / 2.0;
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = side;
    header.bV5Height = -side; // top-down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): how it is asked for
    HBITMAP picture = CreateDIBSection(screen, reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS,
                                       &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (picture == nullptr)
    {
        return nullptr;
    }
    auto* const pixels = static_cast<std::uint32_t*>(bits);
    const auto cover = [](double distance) { return std::clamp(0.5 - distance, 0.0, 1.0); };
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const double away = std::hypot(x + 0.5 - middle, y + 0.5 - middle);
            double white = cover(away - (3.9 * scale));
            double ink = cover(away - (2.5 * scale));
            if (ring)
            {
                white = std::max(white, cover(std::abs(away - (8.0 * scale)) - (2.0 * scale)));
                ink = std::max(ink, cover(std::abs(away - (8.0 * scale)) - (0.9 * scale)));
            }
            const double all = std::max(white, ink);
            const auto part = [&](std::uint8_t one) {
                const double value = all > 0.0 ? ((255.0 * (all - ink)) + (one * ink)) / all : 0.0;
                return static_cast<std::uint32_t>(std::lround(value));
            };
            pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(side)) +
                   static_cast<std::size_t>(x)] =
                (static_cast<std::uint32_t>(std::lround(all * 255.0)) << 24U) | (part(color.r) << 16U) |
                (part(color.g) << 8U) | part(color.b);
        }
    }
    const std::vector<std::uint8_t> nothing(static_cast<std::size_t>(((side + 15) / 16) * 2 * side), 0);
    HBITMAP mask = CreateBitmap(side, side, 1, 1, nothing.data());
    ICONINFO info{};
    info.fIcon = FALSE;
    info.xHotspot = static_cast<DWORD>(side / 2);
    info.yHotspot = static_cast<DWORD>(side / 2);
    info.hbmMask = mask;
    info.hbmColor = picture;
    HCURSOR cursor = mask != nullptr ? CreateIconIndirect(&info) : nullptr;
    if (mask != nullptr)
    {
        DeleteObject(mask);
    }
    DeleteObject(picture);
    return cursor;
}

} // namespace

DotPointer::DotPointer(std::filesystem::path folder)
    : m_mark(std::move(folder) / L"pointer.ours")
{
}

DotPointer::~DotPointer()
{
    leave();
}

void DotPointer::wear(double scale, domain::Color color)
{
    if (!m_worn)
    {
        // First the note, then the pointers: a bar that ends in between leaves too much of a note, never too
        // little.
        std::ofstream note(m_mark, std::ios::binary | std::ios::trunc);
        note << "the pointers of Windows are ours now\n";
        if (!note)
        {
            log::warn("pointer: no note could be left; Windows' pointers stay");
            return;
        }
    }
    m_worn = true;
    m_middle = static_cast<unsigned>(sideOf(scale) / 2);
    constexpr std::array<std::pair<DWORD, bool>, 4> kOurs = {
        {{kArrow, false}, {kArrowWaits, false}, {kWait, false}, {kHand, true}}};
    for (const auto& [which, ring] : kOurs)
    {
        HCURSOR cursor = dot(scale, color, ring);
        if (cursor == nullptr || SetSystemCursor(cursor, which) == FALSE) // it takes the cursor with it
        {
            log::warn("pointer: {} stays as it was ({})", which, GetLastError());
        }
    }
}

bool DotPointer::there() const noexcept
{
    ICONINFO info{};
    if (!m_worn || GetIconInfo(LoadCursorW(nullptr, IDC_ARROW), &info) == FALSE)
    {
        return m_worn;
    }
    if (info.hbmMask != nullptr)
    {
        DeleteObject(info.hbmMask);
    }
    if (info.hbmColor != nullptr)
    {
        DeleteObject(info.hbmColor);
    }
    return info.xHotspot == m_middle && info.yHotspot == m_middle;
}

void DotPointer::leave() noexcept
{
    if (!std::exchange(m_worn, false))
    {
        return;
    }
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0); // the person's, as the registry has them
    std::error_code ec;
    std::filesystem::remove(m_mark, ec);
}

} // namespace rmw::barapp
