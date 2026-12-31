#pragma once

#include "rmw/domain/Rice.hpp"

#include <span>
#include <string>
#include <string_view>

// The parts of a look a person switches on and off one by one: the bar without the widgets, the pointers
// without the sounds. What is off stays as Windows has it, in this look and in the next ones.
namespace rmw::domain
{

struct LookPart
{
    std::string_view id;
    std::string_view module; // the engine's module that changes it in Windows; "": Ricing Manager shows it
};

[[nodiscard]] std::span<const LookPart> lookParts() noexcept;
[[nodiscard]] const LookPart* findLookPart(std::string_view id) noexcept;
// Whether the look says anything of it.
[[nodiscard]] bool hasPart(const Rice& rice, std::string_view part) noexcept;
// The look without those parts. A color one of them lent to another stays as it was.
[[nodiscard]] Rice withoutParts(Rice rice, std::span<const std::string> parts);
// The look with that part alone.
[[nodiscard]] Rice onlyPart(const Rice& rice, std::string_view part);
// `into` with that part as `from` has it.
void takePart(Rice& into, const Rice& from, std::string_view part);

} // namespace rmw::domain
