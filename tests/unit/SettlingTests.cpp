#include "rmw/platform/Settling.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using rmw::platform::Settling;
using Told = std::vector<std::string>;

Settling::Care care(Told& told, const std::string& name)
{
    return {.name = name,
            .look = [&told, name] { told.push_back(name); },
            .changed =
                [&told, name](std::string_view module, Settling::Fields fields) {
                    told.push_back(name + " hears of " + std::string(module) + "." + fields[0]);
                },
            .done = [&told, name] { told.push_back(name + " done"); }};
}

TEST(Settling, EachIsWaitedForByItself)
{
    Settling settling({5ms, 15ms});
    Told told;
    const auto start = std::chrono::steady_clock::now();
    settling.add(care(told, "theme"));
    EXPECT_GE(std::chrono::steady_clock::now() - start, 15ms);
    EXPECT_EQ(told, (Told{"theme", "theme", "theme done"}));
    told.clear();
    settling.finish(); // nothing is left
    EXPECT_TRUE(told.empty());
}

TEST(Settling, TogetherThereIsOneWaitForAll)
{
    Settling settling({5ms, 15ms});
    Told told;
    settling.defer();
    settling.add(care(told, "theme"));
    settling.add(care(told, "color"));
    settling.add(care(told, "theme")); // another one in its place
    EXPECT_TRUE(told.empty()) << "nothing is waited for yet";
    settling.before();
    EXPECT_EQ(told, (Told{"color", "theme"})) << "a look before a module writes its own";
    told.clear();
    const std::vector<std::string> fields{"size"};
    settling.changed("cursors", fields);
    EXPECT_EQ(told, (Told{"color hears of cursors.size", "theme hears of cursors.size"}));
    told.clear();
    settling.finish();
    EXPECT_EQ(told, (Told{"color", "theme", "color", "theme", "color done", "theme done"}));
    told.clear();
    settling.add(care(told, "theme")); // by itself again
    EXPECT_EQ(told, (Told{"theme", "theme", "theme done"}));
}

} // namespace
