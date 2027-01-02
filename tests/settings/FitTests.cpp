// Every page of the settings window, and the file window, at the sizes screens give them (1366x768 at 100% to 175%,
// 1080p, ultrawide), in both languages: nothing is cut, lies over something else or is out of reach. The .slint files
// are read as they are, with a probe in each text and each place that takes a click, and filled with sample data
// (sample.json, by tools/preview/sample.py). A page that is added to `enum Page` is looked at with the others.

#include "../bar/Headless.hpp"
#include "TempDir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

namespace fs = std::filesystem;
using nlohmann::json;
using slint::interpreter::Struct;
using slint::interpreter::Value;
using Instance = slint::ComponentHandle<slint::interpreter::ComponentInstance>;

const fs::path kRoot{RMW_SOURCE_DIR};

std::string read(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

void write(const fs::path& file, std::string_view text)
{
    std::ofstream(file, std::ios::binary) << text;
}

void replaceAll(std::string& text, std::string_view what, std::string_view with)
{
    for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size()))
    {
        text.replace(at, what.size(), with);
    }
}

// ---- what a page says of itself -------------------------------------------------------------------

struct Seen
{
    bool text = false; // or a place that takes a click
    bool frame = false; // of the window itself: the places at its foot lie over the page, which goes on under them
    std::string words;
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    float wantsWidth = 0; // 0: its words wrap
    float wantsHeight = 0;
};

constexpr std::string_view kProbe =
    "export global Probe {\n    in-out property <bool> on;\n"
    "    callback seen(bool, bool, string, float, float, float, float, float, float);\n}\n";

std::string probeOf(bool text, bool frame)
{
    return std::format(
        " property <bool> zz-on: Probe.on; changed zz-on => {{ if (self.zz-on && self.visible) {{ Probe.seen({}, {}, {}, "
        "self.absolute-position.x / 1px, self.absolute-position.y / 1px, self.width / 1px, self.height / 1px, {}); }} }} ",
        text, frame, text ? "self.text" : "\"\"",
        text ? "self.wrap == TextWrap.no-wrap ? self.preferred-width / 1px : 0, self.preferred-height / 1px" : "0, 0");
}

using Words = std::map<std::string, std::string, std::less<>>;

// English<TAB>translation, one a line (scripts/translations.ps1).
Words translations(const fs::path& tsv)
{
    Words words;
    std::istringstream lines(read(tsv));
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (const auto tab = line.find('\t'); tab != std::string::npos)
        {
            words.emplace(line.substr(0, tab), line.substr(tab + 1));
        }
    }
    return words;
}

std::string translated(const std::string& text, const Words& words)
{
    static const std::regex kTexts(R"re(@tr\("((?:[^"\\]|\\.)*)")re");
    std::string out;
    auto from = text.cbegin();
    for (std::sregex_iterator it(text.begin(), text.end(), kTexts), end; it != end; ++it)
    {
        out.append(from, (*it)[0].first);
        std::string id = (*it)[1].str();
        std::string plain = id;
        replaceAll(plain, "\\\"", "\"");
        replaceAll(plain, "\\\\", "\\");
        if (const auto found = words.find(plain); found != words.end())
        {
            id = found->second;
            replaceAll(id, "\\", "\\\\");
            replaceAll(id, "\"", "\\\"");
        }
        out += "@tr(\"" + id + "\"";
        from = (*it)[0].second;
    }
    out.append(from, text.cend());
    return out;
}

std::string probed(std::string text, std::string_view toProbe, bool frame)
{
    // What measures words without showing them is not on the page.
    std::string ruler;
    const auto rulerAt = text.find("component SegmentsRuler");
    if (rulerAt != std::string::npos)
    {
        const auto end = text.find("\n}", rulerAt);
        ruler = text.substr(rulerAt, end - rulerAt);
        text.replace(rulerAt, end - rulerAt, "RULER");
    }
    static const std::regex kText(R"((^|[^\w-])Text \{)");
    static const std::regex kTouch(R"((^|[^\w-])TouchArea \{)");
    std::string out = std::regex_replace(text, kText, "$1Text {" + probeOf(true, frame));
    out = std::regex_replace(out, kTouch, "$1TouchArea {" + probeOf(false, frame));
    if (out == text)
    {
        replaceAll(out, "RULER", ruler);
        return out;
    }
    replaceAll(out, "RULER", ruler);
    return std::format("import {{ Probe }} from \"{}probe.slint\";\n", toProbe) + out;
}

// The pages there are, as api.slint lists them.
std::vector<std::string> pagesOf(const std::string& api)
{
    std::vector<std::string> pages;
    const auto from = api.find("export enum Page {");
    std::istringstream lines(api.substr(from, api.find("\n}", from) - from));
    static const std::regex kName(R"(^\s+([a-z-]+),)");
    for (std::string line; std::getline(lines, line);)
    {
        if (std::smatch name; std::regex_search(line, name, kName))
        {
            pages.push_back(name[1].str());
        }
    }
    return pages;
}

// The windows' sources in a folder of their own, in one language, each with its probes.
void prepare(const fs::path& to, bool portuguese, const std::vector<std::string>& pages)
{
    for (const char* app : {"settings", "files"})
    {
        const fs::path folder = to / "apps" / app;
        fs::create_directories(folder);
        fs::copy(kRoot / "apps" / app / "ui", folder / "ui", fs::copy_options::recursive);
        if (const fs::path resources = kRoot / "apps" / app / "resources"; fs::exists(resources))
        {
            fs::copy(resources, folder / "resources", fs::copy_options::recursive);
        }
        const Words words = portuguese ? translations(kRoot / "apps" / app / "lang" / "pt_BR.tsv") : Words{};
        for (const auto& entry : fs::recursive_directory_iterator(folder / "ui"))
        {
            if (entry.path().extension() != ".slint")
            {
                continue;
            }
            std::string text = translated(read(entry.path()), words);
            const std::string up = fs::relative(to / "apps" / "settings" / "ui", entry.path().parent_path()).generic_string();
            if (entry.path().filename() == "app.slint")
            {
                text = std::regex_replace(text, std::regex(R"(\nexport \{ )"), "\nexport { Probe, ");
                if (std::string_view(app) == "settings")
                {
                    // An enum cannot be set from here: by its number.
                    std::string choose = "    in property <int> zz-page;\n    changed zz-page => { ";
                    for (std::size_t i = 0; i < pages.size(); ++i)
                    {
                        choose += std::format("if (self.zz-page == {}) {{ root.go(Page.{}); }} ", i, pages[i]);
                    }
                    replaceAll(text, "    title: @tr(\"Mira\");\n", "    title: \"\";\n" + choose + "}\n");
                }
            }
            // What is folded away is looked at too.
            replaceAll(text, "property <bool> more;       //", "property <bool> more: true; //");
            write(entry.path(), probed(std::move(text), up + "/", entry.path().filename() == "app.slint"));
        }
    }
    fs::copy(kRoot / "apps" / "resources", to / "apps" / "resources", fs::copy_options::recursive);
    write(to / "apps" / "settings" / "ui" / "probe.slint", kProbe);
}

// ---- the sample data ------------------------------------------------------------------------------

Value valueOf(const json& j)
{
    if (j.is_boolean())
    {
        return {j.get<bool>()};
    }
    if (j.is_number())
    {
        return {j.get<double>()};
    }
    if (j.is_string())
    {
        const auto text = j.get<std::string>();
        if (text == "img:")
        {
            return {slint::Image()};
        }
        if (text.starts_with("img:"))
        {
            return {slint::Image::load_from_path(slint::SharedString((kRoot / text.substr(4)).string()))};
        }
        if (text.size() == 8 && text.starts_with("$#"))
        {
            const auto rgb = static_cast<std::uint32_t>(std::stoul(text.substr(2), nullptr, 16));
            return {slint::Brush(slint::Color::from_rgb_uint8(static_cast<std::uint8_t>(rgb >> 16U),
                                                              static_cast<std::uint8_t>(rgb >> 8U),
                                                              static_cast<std::uint8_t>(rgb)))};
        }
        return {slint::SharedString(text)};
    }
    if (j.is_array())
    {
        slint::SharedVector<Value> items;
        for (const auto& item : j)
        {
            items.push_back(valueOf(item));
        }
        return {items};
    }
    Struct fields;
    for (const auto& [name, item] : j.items())
    {
        if (name != "page")
        {
            fields.set_field(name, valueOf(item));
        }
    }
    return {fields};
}

// The person's own words: a long one may end in "…".
void wordsOf(const json& j, std::vector<std::string>& words)
{
    if (j.is_string())
    {
        words.push_back(j.get<std::string>());
    }
    else if (j.is_structured())
    {
        for (const auto& item : j)
        {
            wordsOf(item, words);
        }
    }
}

json translatedData(const json& j, const Words& words)
{
    if (j.is_string())
    {
        const auto found = words.find(j.get<std::string>());
        return found == words.end() ? j : json(found->second);
    }
    if (!j.is_structured())
    {
        return j;
    }
    json out = j;
    for (const auto& [name, item] : out.items())
    {
        static const std::vector<std::string_view> kShown = {"label", "name", "description", "match-label", "role"};
        if (item.is_structured() || j.is_array() || std::ranges::find(kShown, name) != kShown.end())
        {
            item = translatedData(item, words);
        }
    }
    return out;
}

// ---- looking --------------------------------------------------------------------------------------

struct Size
{
    std::uint32_t width;
    std::uint32_t height;
};
constexpr Size kSizes[] = {{720, 480}, {911, 472}, {1000, 560}, {1093, 566}, {1210, 700}, {1280, 720}, {1920, 1080}, {3440, 1440}};

std::string complaints(const std::vector<Seen>& seen, float width, const std::vector<std::string>& own)
{
    std::string all;
    const auto called = [](const Seen& one) { return one.words.empty() ? std::string("a button") : "\"" + one.words + "\""; };
    std::vector<Seen> texts;
    for (const Seen& one : seen)
    {
        if (one.width < 1 || one.height < 1)
        {
            continue;
        }
        if (one.x < -1 || one.x + one.width > width + 1)
        {
            all += std::format("  {} goes past the side: {:.0f} to {:.0f}\n", called(one), one.x, one.x + one.width);
        }
        if (!one.text || one.words.empty())
        {
            continue;
        }
        if (one.wantsWidth > one.width + 1 && std::ranges::find(own, one.words) == own.end())
        {
            all += std::format("  {} is cut: {:.0f} of {:.0f} at {:.0f},{:.0f}\n", called(one), one.width, one.wantsWidth, one.x, one.y);
        }
        if (one.wantsHeight > one.height + 1.5F && std::ranges::find(own, one.words) == own.end())
        {
            all += std::format("  {} is cut: {:.0f} high of {:.0f} at {:.0f},{:.0f}\n", called(one), one.height, one.wantsHeight, one.x, one.y);
        }
        // Where its words are, not its box.
        Seen ink = one;
        ink.width = one.wantsWidth > 0 ? std::min(one.wantsWidth, one.width) : one.width;
        ink.height = std::min(one.wantsHeight, one.height);
        ink.y += (one.height - ink.height) / 2;
        texts.push_back(std::move(ink));
    }
    for (std::size_t i = 0; i < texts.size(); ++i)
    {
        for (std::size_t j = i + 1; j < texts.size(); ++j)
        {
            const Seen& a = texts[i];
            const Seen& b = texts[j];
            if (a.frame == b.frame && std::min(a.x + a.width, b.x + b.width) - std::max(a.x, b.x) > 3 &&
                std::min(a.y + a.height, b.y + b.height) - std::max(a.y, b.y) > 4)
            {
                all += std::format("  {} lies over {} at {:.0f},{:.0f}\n", called(a), called(b), a.x, a.y);
            }
        }
    }
    return all;
}

void settle()
{
    for (int i = 0; i < 3; ++i)
    {
        static_cast<void>(rmw::test::HeadlessPlatform::last->picture());
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        slint::platform::update_timers_and_animations();
    }
}

std::optional<slint::interpreter::ComponentDefinition> compiled(const fs::path& file)
{
    slint::interpreter::ComponentCompiler compiler;
    compiler.set_style("fluent");
    auto definition = compiler.build_from_path(file.string());
    for (const auto& said : compiler.diagnostics())
    {
        if (said.level == slint::interpreter::DiagnosticLevel::Error)
        {
            ADD_FAILURE() << std::string_view(said.source_file) << ":" << said.line << ": " << std::string_view(said.message);
        }
    }
    return definition;
}

std::vector<Seen> look(const Instance& window, std::vector<Seen>& seen)
{
    seen.clear();
    EXPECT_TRUE(window->set_global_property("Probe", "on", Value(true)));
    settle();
    EXPECT_TRUE(window->set_global_property("Probe", "on", Value(false)));
    settle();
    return seen;
}

void listen(const Instance& window, std::vector<Seen>& seen)
{
    ASSERT_TRUE(window->set_global_callback("Probe", "seen", [&seen](std::span<const Value> said) {
        const auto number = [&](std::size_t i) { return static_cast<float>(said[i].to_number().value_or(0.0)); };
        seen.push_back({said[0].to_bool().value_or(false), said[1].to_bool().value_or(false),
                        std::string(*said[2].to_string()), number(3), number(4), number(5), number(6), number(7),
                        number(8)});
        return Value();
    }));
}

class Fit : public testing::TestWithParam<bool>
{
};

TEST_P(Fit, EveryPageOfTheSettings)
{
    rmw::test::ensureHeadless();
    const bool portuguese = GetParam();
    const rmw::test::TempDir folder;
    const std::vector<std::string> pages = pagesOf(read(kRoot / "apps/settings/ui/api.slint"));
    ASSERT_GT(pages.size(), 15U);
    prepare(folder.path(), portuguese, pages);
    const auto definition = compiled(folder.path() / "apps/settings/ui/app.slint");
    ASSERT_TRUE(definition.has_value());
    const Instance window = definition->create();

    json data = json::parse(read(kRoot / "tests/settings/sample.json"));
    if (portuguese)
    {
        data = translatedData(data, translations(kRoot / "apps/settings/lang/pt_BR.tsv"));
    }
    std::vector<std::string> own;
    wordsOf(data, own);
    for (const auto& [name, item] : data["Api"].items())
    {
        if (name != "page" && name != "notice")
        {
            EXPECT_TRUE(window->set_global_property("Api", name, valueOf(item))) << name;
        }
    }
    window->set_global_callback("Api", "fitted", [](std::span<const Value> said) { return said[0]; });
    window->set_global_callback("Api", "glass", [](std::span<const Value>) { return Value(slint::Image()); });
    window->set_global_callback("Api", "named", [](std::span<const Value> said) { return said[0]; });
    window->set_global_callback("Api", "action-index", [](std::span<const Value>) { return Value(0.0); });
    window->set_global_callback("Api", "match-index", [](std::span<const Value>) { return Value(0.0); });
    window->set_global_callback("Api", "tiling-box", [](std::span<const Value> said) {
        const double i = said[1].to_number().value_or(0.0);
        const double count = std::max(1.0, said[2].to_number().value_or(1.0));
        return Value(Struct{{"x", Value(i / count)}, {"y", Value(0.0)}, {"w", Value(1.0 / count)}, {"h", Value(1.0)}});
    });
    window->set_property("own-frame", Value(true));
    window->set_global_property("Theme", "motion", Value(false));
    std::vector<Seen> seen;
    listen(window, seen);
    window->show();
    for (const Size size : kSizes)
    {
        rmw::test::HeadlessPlatform::last->resize(size.width, size.height);
        EXPECT_TRUE(window->set_property("wide", Value(static_cast<double>(size.width))));
        for (std::size_t page = 0; page < pages.size(); ++page)
        {
            // (From another one: what follows `zz-page` is told of a change.)
            EXPECT_TRUE(window->set_property("zz-page", Value(-1.0)));
            settle();
            EXPECT_TRUE(window->set_property("zz-page", Value(static_cast<double>(page))));
            settle();
            const auto there = look(window, seen);
            EXPECT_GT(there.size(), 8U) << pages[page] << " is empty";
            const std::string wrong = complaints(there, static_cast<float>(size.width), own);
            EXPECT_TRUE(wrong.empty()) << pages[page] << " at " << size.width << "x" << size.height << "\n" << wrong;
        }
    }
    window->hide();
}

INSTANTIATE_TEST_SUITE_P(Languages, Fit, testing::Bool(),
                         [](const testing::TestParamInfo<bool>& one) { return one.param ? "Portuguese" : "English"; });

// The check itself: what it is for is found.
TEST(FitCheck, SaysWhatIsWrong)
{
    const std::vector<std::string> own = {"A name the person gave"};
    EXPECT_EQ(complaints({{true, false, "Fine", 10, 10, 50, 20, 40, 18}}, 720, own), "");
    EXPECT_NE(complaints({{true, false, "Cut", 10, 10, 50, 20, 90, 18}}, 720, own), "");
    EXPECT_EQ(complaints({{true, false, own[0], 10, 10, 50, 20, 90, 18}}, 720, own), "");
    EXPECT_NE(complaints({{false, false, "", 700, 10, 44, 44, 0, 0}}, 720, own), "");
    EXPECT_NE(complaints({{true, false, "One", 10, 10, 50, 20, 40, 18}, {true, false, "Two", 30, 12, 50, 20, 40, 18}}, 720, own), "");
}

// A number is saved as it is typed, and each answer comes a moment later: the one to an earlier digit must not
// take the place of what is there by then (999 typed fast was kept as 99).
TEST(NumberBox, KeepsWhatIsTypedWhileAnEarlierAnswerComes)
{
    rmw::test::ensureHeadless();
    slint::interpreter::ComponentCompiler compiler;
    compiler.set_style("fluent");
    const auto made = compiler.build_from_source(
        "import { NumberBox } from \"common.slint\";\n"
        "export component Typed inherits Window {\n"
        "    in-out property <int> kept: 5;\n"
        "    callback asked(int);\n"
        "    public function begin() { box.focus(); }\n"
        "    box := NumberBox { width: 140px; maximum: 9999; value: root.kept; edited(n) => { root.asked(n); } }\n"
        "}\n",
        (kRoot / "apps/settings/ui/typed.slint").string());
    ASSERT_TRUE(made.has_value());
    const auto instance = made->create();
    std::vector<int> asked;
    ASSERT_TRUE(instance->set_callback("asked", [&](std::span<const Value> arguments) {
        asked.push_back(static_cast<int>(arguments[0].to_number().value_or(-1)));
        return Value();
    }));
    instance->show();
    auto* const window = rmw::test::HeadlessPlatform::last;
    const auto settle = [&] {
        window->resize(200, 60);
        static_cast<void>(window->picture());
        slint::platform::update_timers_and_animations();
    };
    const auto press = [&](std::u8string_view pressed) {
        const slint::SharedString key(
            std::string_view(reinterpret_cast<const char*>(pressed.data()), pressed.size()));
        window->window().dispatch_key_press_event(key);
        window->window().dispatch_key_release_event(key);
        settle();
    };
    const auto answer = [&](int kept) {
        EXPECT_TRUE(instance->set_property("kept", Value(static_cast<double>(kept))));
        settle();
    };
    window->window().dispatch_window_active_changed_event(true);
    ASSERT_TRUE(instance->invoke("begin", {}).has_value());
    settle();
    press(slint::platform::key_codes::End);
    press(slint::platform::key_codes::Backspace);
    press(u8"9");
    press(u8"9");
    answer(9); // to the first digit, with two there
    press(u8"9");
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked.back(), 999);
    answer(99);
    answer(999);
    // Back to what it was before the answer to the change came.
    press(slint::platform::key_codes::Backspace);
    EXPECT_EQ(asked.back(), 99);
    press(u8"9");
    EXPECT_EQ(asked.back(), 999);
    answer(99);
    answer(999);
    // Nothing is waited for: what changes elsewhere shows, and is what the arrows go on from.
    answer(40);
    press(slint::platform::key_codes::UpArrow);
    EXPECT_EQ(asked.back(), 41);
}

} // namespace
