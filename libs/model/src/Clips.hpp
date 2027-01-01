#pragma once

#include "Glb.hpp"
#include "Shape.hpp"

#include <functional>
#include <span>
#include <string>

// The movements that come with a model: which are used, and what is done to them so that it stays where it
// is.
namespace rmw::model
{

// A name of the file's, fit to be shown: no control characters, and not too long.
[[nodiscard]] std::string shortText(std::string text);

// Chooses, reads and keeps the clip of each action in `shape`. `nodes`: where each node of the file is in the
// shape.
void readClips(Glb& glb, const Wishes& wishes, std::span<const int> nodes, Shape& shape);

// Once the shape is measured: no clip takes it away, into the ground or out of the middle.
void steadyClips(Shape& shape);

// Every place of its surface, in the model's own measures.
void eachPlace(const Shape& shape, const Moving& moving, const std::function<void(V3)>& tell);

// The box of it, in the model's own measures.
struct Box
{
    V3 low{1e30F, 1e30F, 1e30F};
    V3 high{-1e30F, -1e30F, -1e30F};
};
[[nodiscard]] Box boxOf(const Shape& shape, const Moving& moving);

} // namespace rmw::model
