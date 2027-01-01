// The person's own 3D models for the companion (ui/pages/friends.slint, the section "Yours"): chosen from a file,
// looked at before they are taken, and kept in <data>\\companion.

#include "SettingsApp.hpp"

#include "OwnModel.hpp"
#include "Shell.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

namespace fs = std::filesystem;
namespace buddy = bar::buddy;
using ipc::Json;

constexpr std::size_t kMostModels = 24;
constexpr float kSquare = 78.0F; // of its room, for its card

slint::SharedString shared(std::string_view value)
{
    return {value};
}

std::string nameOf(const fs::path& file)
{
    return utf16To8Lossy(file.filename().native());
}

// Where something is drawn, its right and bottom not of it.
struct Box
{
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

Box boxOf(const buddy::Picture& drawn)
{
    Box box{drawn.width, drawn.height, 0, 0};
    for (int y = 0; y < drawn.height; ++y)
    {
        for (int x = 0; x < drawn.width; ++x)
        {
            const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(drawn.width)) +
                                   static_cast<std::size_t>(x);
            if ((drawn.bgra[at] >> 24U) > 8U)
            {
                box = {std::min(box.left, x), std::min(box.top, y), std::max(box.right, x + 1), y + 1};
            }
        }
    }
    return box.right == 0 ? Box{0, 0, drawn.width, drawn.height} : box;
}

// It stands and looks at us, a little to the side, as the animals on the other cards.
slint::Image cardOf(const model::Model& own, const model::Fit& fit, float length, float scaleFactor)
{
    const int side = static_cast<int>(std::lround(length * scaleFactor));
    float scale = static_cast<float>(side) / kSquare;
    model::State state;
    state.pose.yaw = 0.42F;
    buddy::Picture drawn;
    model::Painter painter;
    painter.draw(own, state, fit, scale, drawn);
    Box box = boxOf(drawn);
    // (A model may be wider than an animal: all of it is on the card.)
    const int longest = std::max(box.right - box.left, box.bottom - box.top);
    if (longest > side - 2)
    {
        scale *= static_cast<float>(side - 2) / static_cast<float>(longest + 1);
        painter.draw(own, state, fit, scale, drawn);
        box = boxOf(drawn);
    }
    const int left = ((box.left + box.right) - side) / 2;
    const int top = box.bottom - side + 1;
    slint::SharedPixelBuffer<slint::Rgba8Pixel> pixels(static_cast<std::uint32_t>(side), static_cast<std::uint32_t>(side));
    slint::Rgba8Pixel* to = pixels.begin();
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x, ++to)
        {
            const int fromX = x + left;
            const int fromY = y + top;
            const bool inside = fromX >= 0 && fromY >= 0 && fromX < drawn.width && fromY < drawn.height;
            const std::uint32_t pixel =
                inside ? drawn.bgra[(static_cast<std::size_t>(fromY) * static_cast<std::size_t>(drawn.width)) +
                                    static_cast<std::size_t>(fromX)]
                       : 0U;
            const std::uint32_t alpha = pixel >> 24U;
            const auto part = [&](unsigned shift) {
                return static_cast<std::uint8_t>(alpha == 0 ? 0 : std::min(255U, ((pixel >> shift) & 0xFFU) * 255U / alpha));
            };
            *to = {part(16), part(8), part(0), static_cast<std::uint8_t>(alpha)};
        }
    }
    return slint::Image(pixels);
}

} // namespace

// The models there are, read one after the other away from the window; each card comes as it is ready.
void SettingsApp::readOwnBuddies()
{
    const fs::path folder = barapp::companionFolder(m_dataDirectory);
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec))
    {
        if (entry.is_regular_file(ec) && domain::isModelName(nameOf(entry.path())) && files.size() < kMostModels)
        {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    std::erase_if(m_ownBuddies, [&](const OwnBuddy& one) {
        return std::ranges::none_of(files, [&](const fs::path& file) { return nameOf(file) == one.name; });
    });
    for (const fs::path& file : files)
    {
        const std::string name = nameOf(file);
        if (std::ranges::find(m_ownBuddies, name, &OwnBuddy::name) != m_ownBuddies.end())
        {
            continue;
        }
        m_ownBuddies.push_back({name, std::nullopt});
        auto read = std::make_shared<std::optional<model::Model>>();
        background(
            [file, read]() -> Reply {
                if (auto model = barapp::readModel(file))
                {
                    *read = std::move(*model);
                }
                return Json::object();
            },
            [this, name, read](const Reply&) {
                const auto known = std::ranges::find(m_ownBuddies, name, &OwnBuddy::name);
                if (known != m_ownBuddies.end())
                {
                    known->model = *read;
                    showOwnBuddies();
                }
            },
            false);
    }
    showOwnBuddies();
}

void SettingsApp::showOwnBuddies()
{
    if (!m_settings)
    {
        return;
    }
    const auto& api = m_ui->global<Api>();
    const domain::BuddySettings& now = m_settings->buddy;
    const bool own = now.kind == domain::kOwnBuddy;
    std::vector<BuddyChoice> cards = {{{}, m_ui->global<Words>().invoke_buddy({}), {}, !now.there(), 2}};
    for (const OwnBuddy& one : m_ownBuddies)
    {
        const bool there = own && one.name == now.model;
        BuddyChoice card;
        card.id = shared("own:" + one.name);
        card.name = shared(one.name.substr(0, one.name.size() - 4));
        card.there = there;
        card.family = 2;
        if (one.model)
        {
            card.picture = cardOf(*one.model, there ? barapp::fitOf(now) : model::Fit{}, 92.0F, m_ui->window().scale_factor());
        }
        cards.push_back(std::move(card));
    }
    api.set_buddy_models(std::make_shared<slint::VectorModel<BuddyChoice>>(std::move(cards)));
    api.set_buddy_own(own);
    api.set_buddy_grown(static_cast<float>(now.grown));
    api.set_buddy_high(static_cast<float>(now.high));
    if (own)
    {
        api.set_buddy_family(2);
    }
}

void SettingsApp::takeModel(const fs::path& file)
{
    const auto& api = m_ui->global<Api>();
    api.set_buddy_refused({});
    api.set_buddy_reading(true);
    const bool pt = api.get_portuguese();
    const fs::path folder = barapp::companionFolder(m_dataDirectory);
    struct Taken
    {
        std::string name;
        std::string why;
        std::optional<model::Model> model;
    };
    auto taken = std::make_shared<Taken>();
    background(
        [file, folder, taken, pt]() -> Reply {
            auto model = barapp::readModel(file);
            if (!model)
            {
                log::info("settings: a model was refused: {}", model.error().toString());
                const auto problem = model::problemOf(model.error());
                taken->why = problem != model::Problem::None
                                 ? std::string(model::wordsOf(problem, pt))
                                 : std::string(pt ? "N\u00E3o deu para abrir esse arquivo." : "That file could not be opened.");
                return Json::object();
            }
            // A copy of it, under a name of its own: the file may go away, and nothing of theirs is written over.
            std::string stem = utf16To8Lossy(file.stem().native());
            std::erase_if(stem, [](char c) {
                return static_cast<unsigned char>(c) < 0x20 || std::string_view(R"(\/:*?"<>|)").contains(c);
            });
            constexpr std::size_t kLongest = 80;
            while (stem.size() > kLongest || (!stem.empty() && (static_cast<unsigned char>(stem.back()) & 0xC0U) == 0x80U && stem.size() > kLongest - 4))
            {
                stem.pop_back();
            }
            if (stem.empty() || stem.front() == '.' || stem.front() == ' ')
            {
                stem = "modelo";
            }
            std::error_code ec;
            fs::create_directories(folder, ec);
            for (int i = 1; i < 1'000; ++i)
            {
                taken->name = i == 1 ? stem + ".glb" : std::format("{} {}.glb", stem, i);
                if (domain::isModelName(taken->name) && !fs::exists(folder / utf8To16Lossy(taken->name), ec))
                {
                    break;
                }
            }
            if (!fs::copy_file(file, folder / utf8To16Lossy(taken->name), ec))
            {
                taken->why = pt ? "N\u00E3o deu para copiar o arquivo." : "The file could not be copied.";
                return Json::object();
            }
            taken->model = std::move(*model);
            return Json::object();
        },
        [this, taken](const Reply&) {
            const auto& api = m_ui->global<Api>();
            api.set_buddy_reading(false);
            api.set_buddy_refused(shared(taken->why));
            if (!taken->model)
            {
                return;
            }
            m_ownBuddies.push_back({taken->name, taken->model});
            changeBuddy([&](domain::BuddySettings& buddy) {
                buddy.kind = domain::kOwnBuddy;
                buddy.model = taken->name;
                buddy.coat.clear();
                buddy.turn = 0;
                buddy.grown = 100;
                buddy.high = 0;
            });
            showOwnBuddies();
        },
        false);
}

void SettingsApp::bindOwnBuddy()
{
    const auto& api = m_ui->global<Api>();
    api.on_buddy_model_pick([this] {
        if (const auto file = pickFile(window(), {{L"3D (glTF)", L"*.glb"}}))
        {
            takeModel(*file);
        }
    });
    api.on_buddy_model_remove([this](const slint::SharedString&) {
        if (!m_settings || m_settings->buddy.kind != domain::kOwnBuddy || !domain::isModelName(m_settings->buddy.model))
        {
            return;
        }
        const std::string name = m_settings->buddy.model;
        changeBuddy([](domain::BuddySettings& buddy) {
            buddy.kind.clear();
            buddy.model.clear();
        });
        // (Our copy: the person's own file stays where it is.)
        std::error_code ec;
        fs::remove(barapp::companionFolder(m_dataDirectory) / utf8To16Lossy(name), ec);
        std::erase_if(m_ownBuddies, [&](const OwnBuddy& one) { return one.name == name; });
        showOwnBuddies();
    });
    const auto change = [this](const std::function<void(domain::BuddySettings&)>& how) {
        changeBuddy(how);
        showOwnBuddies();
    };
    api.on_buddy_model_turn([change] { change([](domain::BuddySettings& buddy) { buddy.turn = (buddy.turn + 1) % 4; }); });
    api.on_buddy_model_grown([change](float value) {
        change([value](domain::BuddySettings& buddy) { buddy.grown = std::clamp(static_cast<int>(std::lround(value)), 50, 160); });
    });
    api.on_buddy_model_high([change](float value) {
        change([value](domain::BuddySettings& buddy) { buddy.high = std::clamp(static_cast<int>(std::lround(value)), 0, 40); });
    });
}

} // namespace rmw::settingsapp
