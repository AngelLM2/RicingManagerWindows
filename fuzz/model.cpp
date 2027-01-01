// A 3D model for the companion (3.4): a .glb from anyone, read and then drawn at every frame. What is read
// has to be drawable whatever it says.

#include "rmw/model/Model.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

// NOLINTNEXTLINE(misc-use-internal-linkage): libFuzzer's entry point
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace rmw;
    // A picture of whatever is there: how a real one is opened is not ours.
    const model::Decoder decoder = [](std::span<const std::byte> file,
                                      std::uint32_t) -> Result<model::Bitmap> {
        const auto side = static_cast<std::uint32_t>(file.size() % 9);
        return model::Bitmap{side, side, std::vector<std::uint32_t>(std::size_t{side} * side, 0x80FF8040U)};
    };
    const auto read = model::load(std::span(reinterpret_cast<const std::byte*>(data), size), decoder);
    if (!read)
    {
        return 0;
    }
    static model::Painter painter;
    static bar::buddy::Picture picture;
    model::State state;
    for (std::size_t i = 0; i < model::kActions; ++i)
    {
        state.before = state.now;
        state.now = {static_cast<model::Action>(i), 0.37F * static_cast<float>(i)};
        state.blend = 0.5F;
        state.pose.yaw = 1.1F * static_cast<float>(i);
        state.pose.headYaw = 0.3F;
        state.asleep = i == model::kActions - 1 ? 1.0F : 0.0F;
        painter.draw(*read, state, {.quarters = static_cast<int>(i)}, 1.0F, picture);
    }
    return 0;
}
