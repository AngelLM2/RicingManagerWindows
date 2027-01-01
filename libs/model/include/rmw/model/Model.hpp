#pragma once

#include "rmw/bar/Buddy.hpp"
#include "rmw/base/Error.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A companion of one's own: a 3D model file (glTF 2.0, one .glb) drawn as the animals are
// (rmw/bar/Buddy.hpp): the same room, the same light, the same white line around it and shadow under it,
// moved by the same pose. The file comes from anywhere: all of it is checked before any of it is used, and
// nothing outside it is ever opened.
namespace rmw::model
{

// What it can be doing. A model may bring a clip for each; what it has no clip for, it does in our way.
enum class Action : std::uint8_t
{
    Idle,
    Walk,
    Run,
    Jump,
    Sit,
    Sleep,
};
inline constexpr std::size_t kActions = 6;
[[nodiscard]] std::string_view idOf(Action action) noexcept; // "idle"...

// Why a file cannot be used. It goes in the error's nativeCode(), so that a window says it in its own
// language.
enum class Problem : std::uint8_t
{
    None,
    NotAModel,
    OldVersion,
    TooBig,     // the file
    TooMuch,    // what is in it
    Damaged,    // cut short, or it points outside itself
    Outside,    // parts of it are in other files
    Compressed, // Draco, meshopt
    Textures,   // in a format we do not read (KTX2, WebP)
    Sparse,
    Needs,   // something else it says it cannot do without
    Nothing, // no surface in it
};
[[nodiscard]] Problem problemOf(const Error& error) noexcept;
// For people: one or two sentences.
[[nodiscard]] std::string_view wordsOf(Problem problem, bool portuguese) noexcept;

// What is worth knowing of a model that can be used.
enum class Note : std::uint8_t
{
    Lighter,       // it had too many triangles for its size on the screen: drawn with fewer
    NoTexture,     // a picture of it could not be opened: its plain color is there instead
    MorphsIgnored, // shapes that change by themselves (faces) stay still
    LinesIgnored,  // points and lines are not drawn
    NoClips,       // it moves in our way
    ClipsUnknown,  // it has clips, but no name we know
};
[[nodiscard]] std::string_view wordsOf(Note note, bool portuguese) noexcept;

// A picture, opened: BGRA, not premultiplied, row by row, top first.
struct Bitmap
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint32_t> bgra;
};
// Opens a PNG or a JPEG. Its size was looked at before (limits::kModelMaxTextureSide). It may come back
// smaller: nothing above `enough` pixels a side is kept.
using Decoder = std::function<Result<Bitmap>(std::span<const std::byte> file, std::uint32_t enough)>;

// What a person may choose when it is read.
struct Wishes
{
    std::array<std::string, kActions> clips; // the clip for each action; empty: by its name
};

struct About
{
    std::string name;          // may be empty
    std::size_t triangles = 0; // in the file
    std::size_t drawn = 0;
    std::vector<std::string> clips;    // all of them, as they are named in it
    std::array<int, kActions> plays{}; // which of `clips`; -1: none
    std::vector<Note> notes;
    std::size_t bytes = 0; // what it keeps in memory
};

struct Shape; // ours (src/Shape.hpp)

// Never changes once read: two threads may draw the same one. Cheap to copy.
class Model
{
public:
    explicit Model(std::shared_ptr<const Shape> shape) noexcept;
    [[nodiscard]] const About& about() const noexcept;
    [[nodiscard]] bool has(Action action) const noexcept; // a clip of its own
    [[nodiscard]] const Shape& shape() const noexcept { return *m_shape; }

private:
    std::shared_ptr<const Shape> m_shape; // never null
};

[[nodiscard]] Result<Model> load(std::span<const std::byte> file, const Decoder& decoder,
                                 const Wishes& wishes = {});

// The action a clip's name says, in English or in Portuguese, however it is written ("Armature|Walk_Cycle",
// "CORRENDO"). `sure` is how well: 0 exact, more is worse.
struct Named
{
    Action action = Action::Idle;
    int sure = 0;
};
[[nodiscard]] std::optional<Named> actionNamed(std::string_view clip);

// How it stands in its room. Every model is turned and made as large as ours by itself; this is for the ones
// that were made some other way.
struct Fit
{
    int quarters = 0;    // of a turn, each to our right
    float size = 1.0F;   // 0.5 to 1.6; never so large that it is cut
    float height = 0.0F; // off the ground, in units
};

// How it stands at one instant.
struct State
{
    struct Playing
    {
        Action action = Action::Idle;
        float at = 0.0F; // seconds of its clip
    };
    bar::buddy::Pose pose;
    Playing now;
    Playing before;      // what it was doing
    float blend = 1.0F;  // 0: still that; 1: all of it is `now`
    float moving = 0.0F; // 1: it runs
    float asleep = 0.0F; // 1: deeply
};

// What the companion's mind (BuddyMind.hpp) says now.
struct Moment
{
    bar::buddy::Pose pose;
    float x = 0.0F; // its feet, in units
    float y = 0.0F;
    float up = 0.0F; // on its way to what was clicked
    bool asleep = false;
};

// From one moment to the next: which clip, where in it, and how one becomes the other.
class Life
{
public:
    void step(const Model& model, const Moment& moment, float seconds);
    [[nodiscard]] const State& state() const noexcept { return m_state; }

private:
    void begin(Action action);

    State m_state;
    float m_x = 0.0F;
    float m_y = 0.0F;
    float m_speed = 0.0F; // units a second
    bool m_there = false;
};

// Draws models, and keeps what it needs from one frame to the next: after the first, nothing is allocated.
class Painter
{
public:
    Painter();
    ~Painter();
    Painter(Painter&&) noexcept;
    Painter& operator=(Painter&&) noexcept;
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // `scale` pixels to the unit, in the room of the others (bar::buddy::kWide, kTall).
    void draw(const Model& model, const State& state, const Fit& fit, float scale, bar::buddy::Picture& into);

private:
    struct Memory;
    std::unique_ptr<Memory> m_memory;
};

} // namespace rmw::model
