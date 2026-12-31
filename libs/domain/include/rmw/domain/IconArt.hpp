#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Icons drawn by us, in the look's colors: [icons] pack in a rice. The same shapes, painted in the way of
// each pack. Pure arithmetic: the same bytes on any PC.
namespace rmw::domain
{

struct IconColors
{
    Color main{47, 160, 244, 255};   // the folders
    Color second{126, 211, 33, 255}; // what stands on them, and the small things
    friend bool operator==(const IconColors&, const IconColors&) = default;
};

// What a pack has an icon for.
enum class IconSubject : std::uint8_t
{
    ThisPc,
    RecycleBin,
    RecycleBinFull,
    Network,
    UserFiles,
    ControlPanel,
    Desktop,
    Documents,
    Downloads,
    Pictures,
    Music,
    Videos,
    Folder,
    Drive,
};
inline constexpr std::size_t kIconSubjectCount = 14;

[[nodiscard]] IconSubject subjectOf(DesktopIcon icon) noexcept;
[[nodiscard]] IconSubject subjectOf(UserFolder folder) noexcept;
[[nodiscard]] IconSubject subjectOf(MachineIcon icon) noexcept;

// Every pack, in the order they are offered.
[[nodiscard]] std::span<const IconPack> iconPacks() noexcept;

// The colors a rice's drawn icons have: its accent, and another of its colors that goes with it.
[[nodiscard]] IconColors iconColorsOf(const Rice& rice);

// An .ico with every size Windows asks for, from 16 to 256.
[[nodiscard]] std::vector<std::byte> drawIconFile(IconPack pack, const IconColors& colors,
                                                  IconSubject subject);
// A picture of it `side` x `side` pixels, straight RGBA, for whoever offers it.
[[nodiscard]] std::vector<std::uint8_t> drawIconPicture(IconPack pack, const IconColors& colors,
                                                        IconSubject subject, int side);

} // namespace rmw::domain
