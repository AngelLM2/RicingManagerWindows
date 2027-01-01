#include "rmw/bar/PluginKeys.hpp"

#include <gtest/gtest.h>

#include <string>

namespace
{

using namespace rmw;

domain::Value city(std::string name)
{
    return domain::Value{domain::Value::Table{{"city", domain::Value{std::move(name)}}}};
}

// Up to 3.3 the bar made in place of another took its number, and its widgets went with the old one: every
// change of a bar left its plugins without a voice.
TEST(PluginKeys, ABarMadeAgainKeepsTheNamesOfItsWidgets)
{
    bar::PluginKeys keys({{"0/w1", "io.x.clock", {}, 0}, {"0/w3", "io.x.weather", city("Lisboa"), 0}});
    EXPECT_EQ(keys.take("io.x.weather", city("Lisboa"), 0, "1/w0"), "0/w3");
    EXPECT_EQ(keys.take("io.x.clock", {}, 0, "1/w1"), "0/w1");
    EXPECT_EQ(keys.take("io.x.clock", {}, 0, "1/w2"), "1/w2"); // each name once
}

TEST(PluginKeys, TwoOfTheSamePluginAreToldApartByTheirSettings)
{
    bar::PluginKeys keys({{"0/w1", "io.x.weather", city("Lisboa"), 0}, {"0/w2", "io.x.weather", city("Porto"), 0}});
    EXPECT_EQ(keys.take("io.x.weather", city("Porto"), 0, "1/w0"), "0/w2"); // moved before the other
    EXPECT_EQ(keys.take("io.x.weather", city("Braga"), 0, "1/w1"), "0/w1"); // another city: the one left
}

TEST(PluginKeys, ABarThatStaysKeepsItsOwnAndTheReplacedOneIsAskedFirst)
{
    bar::PluginKeys keys({{"0/w1", "io.x.clock", {}, 0}, {"1/w1", "io.x.clock", {}, 1}, {"2/w1", "io.x.clock", {}, 2}});
    keys.keep(0);
    EXPECT_EQ(keys.take("io.x.clock", {}, 2, "3/w0"), "2/w1");
    EXPECT_EQ(keys.take("io.x.clock", {}, 9, "3/w1"), "1/w1");
    EXPECT_EQ(keys.take("io.x.clock", {}, 9, "3/w2"), "3/w2");
}

} // namespace
