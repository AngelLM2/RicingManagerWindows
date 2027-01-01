#include "rmw/providers/Brightness.hpp"
#include "rmw/providers/Outputs.hpp"
#include "rmw/providers/Radios.hpp"
#include "rmw/providers/Wifi.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include "rmw/providers/Workbench.hpp"

#include <atomic>
#include <memory>
#include <thread>
#endif

// What the control panel asks of Windows, over made-up cards, radios and screens: the machines the tests run
// on have none.
namespace
{

using namespace rmw::providers;
using namespace std::chrono_literals;

WifiSeen seen(std::string name, int quality, WifiKind kind = WifiKind::Wpa2, std::string profile = {},
              bool joined = false)
{
    return {std::move(name), std::move(profile), quality, kind, false, joined};
}

// ---- the list -----------------------------------------------------------------------------------------

TEST(Wifi, ANetworkIsOneRowHoweverManyTimesItIsSeen)
{
    const auto rows =
        arrangeNetworks({seen("Cafe", 30), seen("Casa", 40), seen("Casa", 88, WifiKind::Wpa3, "Casa", true),
                         seen("Cafe", 71), seen("", 99), seen("Longe", 5)});
    ASSERT_EQ(rows.size(), 3U) << "one that hides its name is not shown";
    EXPECT_EQ(rows[0].name, "Casa");
    EXPECT_TRUE(rows[0].joined);
    EXPECT_EQ(rows[0].profile, "Casa");
    EXPECT_EQ(rows[0].kind, WifiKind::Wpa3) << "as its profile joins it";
    EXPECT_EQ(rows[1].name, "Cafe");
    EXPECT_EQ(rows[1].bars, 2) << "the strongest of them";
    EXPECT_EQ(rows[2].bars, 0);
}

TEST(Wifi, NearNetworksComeFirstAndDoNotChangePlacesForNothing)
{
    const auto first = arrangeNetworks({seen("B", 90), seen("A", 80), seen("Z", 20), seen("M", 50)});
    const auto later = arrangeNetworks({seen("B", 75), seen("A", 95), seen("Z", 25), seen("M", 45)});
    EXPECT_EQ(first, later);
    EXPECT_EQ(first[0].name, "A");
    EXPECT_EQ(first[2].name, "M");
    EXPECT_EQ(first[3].name, "Z");
}

TEST(Wifi, ManyNetworksAreCut)
{
    std::vector<WifiSeen> all;
    for (int i = 0; i < 300; ++i)
    {
        all.push_back(seen("net" + std::to_string(i), i % 100));
    }
    EXPECT_EQ(arrangeNetworks(all).size(), kMostNetworks);
}

TEST(Wifi, ANameIsAlwaysFitToBeDrawn)
{
    EXPECT_EQ(networkName("Jo\xC3\xA3o"), "Jo\xC3\xA3o");
    EXPECT_EQ(networkName("Jo\xE3o"), "Jo?o") << "half a character would end the bar";
    EXPECT_EQ(networkName("a\nb"), "a b");
    EXPECT_EQ(networkName(std::string("\0\0\0", 3)), "") << "how a hidden one comes";
}

// ---- the profile --------------------------------------------------------------------------------------

WifiNetwork network(std::string name, WifiKind kind)
{
    return arrangeNetworks({seen(std::move(name), 80, kind)}).at(0);
}

TEST(Wifi, APasswordGoesIntoTheProfileAsItWasTyped)
{
    const auto profile = wifiProfile(network("Ana & Z\xC3\xA9 <5G>", WifiKind::Wpa2), "a<b&c\"d'e>f");
    ASSERT_TRUE(profile.has_value());
    const std::string xml(profile->view());
    EXPECT_NE(xml.find("<name>Ana &amp; Z\xC3\xA9 &lt;5G&gt;</name>"), std::string::npos) << xml;
    EXPECT_NE(xml.find("<keyMaterial>a&lt;b&amp;c&quot;d&apos;e&gt;f</keyMaterial>"), std::string::npos)
        << xml;
    EXPECT_NE(xml.find("<hex>416E61202620"), std::string::npos) << xml;
    EXPECT_NE(xml.find("<authentication>WPA2PSK</authentication><encryption>AES</encryption>"),
              std::string::npos);
    EXPECT_NE(xml.find("<connectionMode>auto</connectionMode>"), std::string::npos);
    EXPECT_NE(xml.find("passPhrase"), std::string::npos);
}

TEST(Wifi, EachKindHasItsProfile)
{
    const std::string key(64, 'a');
    EXPECT_NE(wifiProfile(network("N", WifiKind::Wpa3), "password")->view().find("WPA3SAE"),
              std::string_view::npos);
    EXPECT_NE(wifiProfile(network("N", WifiKind::Wpa2), key)->view().find("networkKey"),
              std::string_view::npos);
    const auto open = wifiProfile(network("N", WifiKind::Open), "");
    ASSERT_TRUE(open.has_value());
    EXPECT_EQ(open->view().find("sharedKey"), std::string_view::npos);
    EXPECT_NE(open->view().find(">manual<"), std::string_view::npos) << "never joined by itself";
    EXPECT_NE(wifiProfile(network("N", WifiKind::OpenSecret), "")->view().find("OWE"),
              std::string_view::npos);
    EXPECT_FALSE(wifiProfile(network("N", WifiKind::Company), "password").has_value());
    EXPECT_FALSE(wifiProfile(network("N", WifiKind::Other), "password").has_value());
    EXPECT_FALSE(wifiProfile(network("N", WifiKind::Wpa2), "short").has_value());
}

TEST(Wifi, WhatIsAPassword)
{
    EXPECT_FALSE(goodPassword("1234567"));
    EXPECT_TRUE(goodPassword("12345678"));
    EXPECT_TRUE(goodPassword(std::string(63, 'x')));
    EXPECT_FALSE(goodPassword(std::string(64, 'x'))) << "64 is a key, in hexadecimal";
    EXPECT_TRUE(goodPassword(std::string(64, 'F')));
    EXPECT_FALSE(goodPassword("senh\xC3\xA3o bom"));
}

TEST(Wifi, ASecretIsWipedWithItsOwner)
{
    std::string text = "a password that is long enough to live on the heap";
    const char* const where = text.data();
    const std::size_t length = text.size();
    Secret secret(std::move(text));
    ASSERT_EQ(secret.view().data(), where) << "moved, not copied";
    Secret other(std::move(secret));
    EXPECT_TRUE(secret.empty()); // NOLINT(bugprone-use-after-move): what this is about
    EXPECT_EQ(other.view().size(), length);
    std::string plain = "gone";
    wipe(plain.data(), plain.size());
    EXPECT_EQ(plain, std::string(4, '\0'));
}

// ---- joining ------------------------------------------------------------------------------------------

// A card that does as it is told, and a router that knows its password.
struct Card
{
    WifiReading reading{true, true, false, false, false, {}};
    std::vector<WifiNews> news;
    std::vector<std::string> did;
    std::string saved; // the profile it was given
    WifiPort::Answer answer = WifiPort::Answer::Done;
};

class CardPort final : public WifiPort
{
public:
    explicit CardPort(Card& card)
        : m_card(&card)
    {
    }
    WifiReading read() override { return m_card->reading; }
    void scan() override { m_card->did.emplace_back("scan"); }
    Answer turn(bool on) override
    {
        m_card->did.emplace_back(on ? "on" : "off");
        if (m_card->answer == Answer::Done)
        {
            m_card->reading.on = on;
        }
        return m_card->answer;
    }
    Answer save(const Secret& profile) override
    {
        m_card->did.emplace_back("save");
        m_card->saved = profile.view();
        return m_card->answer;
    }
    Answer join(const std::string& ssid, const std::string& profile) override
    {
        m_card->did.push_back("join " + ssid + " by " + profile);
        return m_card->answer;
    }
    Answer leave() override
    {
        m_card->did.emplace_back("leave");
        return m_card->answer;
    }
    Answer forget(const std::string& profile) override
    {
        m_card->did.push_back("forget " + profile);
        return m_card->answer;
    }
    std::vector<WifiNews> news() override { return std::exchange(m_card->news, {}); }

private:
    Card* m_card;
};

struct Person
{
    Card card;
    WifiState sees;
    int told = 0;
    WifiBrain::Clock::time_point now{1h};
    WifiBrain brain{std::make_unique<CardPort>(card),
                    [this](const WifiState& state) {
                        sees = state;
                        ++told;
                    },
                    [this] { return now; }};

    Person()
    {
        card.reading.seen = {seen("Casa", 90, WifiKind::Wpa2, "Casa"), seen("Vizinho", 70),
                             seen("Praca", 60, WifiKind::Open), seen("Firma", 50, WifiKind::Company)};
        (void)brain.turn();
        card.did.clear();
    }
    bool did(const std::string& what) { return std::ranges::find(card.did, what) != card.did.end(); }
};

TEST(WifiBrain, ScansWhileSomebodyLooksAndTellsOnlyWhatChanged)
{
    Person ana;
    EXPECT_EQ(ana.told, 1);
    (void)ana.brain.turn();
    EXPECT_EQ(ana.told, 1);
    EXPECT_FALSE(ana.did("scan"));
    ana.now += 16s;
    (void)ana.brain.turn();
    EXPECT_TRUE(ana.did("scan"));
}

TEST(WifiBrain, AKnownNetworkIsJoinedByItsProfile)
{
    Person ana;
    ana.brain.join("Casa", Secret());
    EXPECT_FALSE(ana.did("save"));
    EXPECT_TRUE(ana.did("join Casa by Casa"));
    EXPECT_TRUE(ana.brain.busy());
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::Joining);
    EXPECT_EQ(ana.sees.stepOf, "Casa");
    ana.card.news = {WifiNews::Changed, WifiNews::Joined};
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::None);
    EXPECT_FALSE(ana.brain.busy());
}

TEST(WifiBrain, AWrongPasswordIsSaidAndItsProfileDoesNotStay)
{
    Person ana;
    ana.brain.join("Vizinho", Secret(std::string_view("not the one")));
    EXPECT_NE(ana.card.saved.find("not the one"), std::string::npos);
    EXPECT_TRUE(ana.did("join Vizinho by Vizinho"));
    ana.card.news = {WifiNews::WrongKey};
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::WrongKey);
    EXPECT_EQ(ana.sees.stepOf, "Vizinho");
    EXPECT_TRUE(ana.did("forget Vizinho"));
    // The right one.
    ana.card.did.clear();
    ana.brain.join("Vizinho", Secret(std::string_view("the right one")));
    ana.card.news = {WifiNews::Joined};
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::None);
    EXPECT_FALSE(ana.did("forget Vizinho"));
}

TEST(WifiBrain, APasswordTooShortIsNotEvenTried)
{
    Person ana;
    ana.brain.join("Vizinho", Secret(std::string_view("curta")));
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::WrongKey);
    EXPECT_TRUE(ana.card.did.empty());
}

TEST(WifiBrain, AKnownNetworkWhosePasswordChangedKeepsItsProfile)
{
    Person ana;
    ana.brain.join("Casa", Secret());
    ana.card.news = {WifiNews::WrongKey};
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::WrongKey);
    EXPECT_FALSE(ana.did("forget Casa")) << "it was the person's";
    ana.brain.join("Casa", Secret(std::string_view("the new password")));
    EXPECT_TRUE(ana.did("save"));
    EXPECT_TRUE(ana.did("join Casa by Casa"));
}

TEST(WifiBrain, NoAnswerEndsByItself)
{
    Person ana;
    ana.brain.join("Praca", Secret());
    EXPECT_TRUE(ana.did("save")) << "an open one needs a profile, and no password";
    (void)ana.brain.turn();
    EXPECT_TRUE(ana.brain.busy());
    ana.now += 30s;
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::NoAnswer);
    EXPECT_FALSE(ana.brain.busy());
    EXPECT_TRUE(ana.did("forget Praca"));
}

TEST(WifiBrain, SomebodyElsesConnectionIsNotOurs)
{
    Person ana;
    ana.card.news = {WifiNews::WrongKey, WifiNews::Failed};
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::None);
}

TEST(WifiBrain, ACompanysNetworkIsNotTriedWithAPassword)
{
    Person ana;
    ana.brain.join("Firma", Secret(std::string_view("password")));
    (void)ana.brain.turn();
    EXPECT_TRUE(ana.card.did.empty());
}

TEST(WifiBrain, WithoutTheLocationThereIsNoListAndItIsSaid)
{
    Person ana;
    ana.card.reading.denied = true;
    ana.card.reading.linked = true;
    (void)ana.brain.turn();
    EXPECT_TRUE(ana.sees.denied);
    EXPECT_TRUE(ana.sees.linked);
    EXPECT_TRUE(ana.sees.networks.empty());
}

TEST(WifiBrain, OffAndOnAndWhenWindowsSaysNo)
{
    Person ana;
    ana.brain.power(false);
    (void)ana.brain.turn();
    EXPECT_FALSE(ana.sees.on);
    EXPECT_TRUE(ana.sees.networks.empty());
    ana.card.answer = WifiPort::Answer::Refused;
    ana.brain.power(true);
    (void)ana.brain.turn();
    EXPECT_EQ(ana.sees.step, WifiStep::Refused);
    EXPECT_FALSE(ana.sees.on);
}

TEST(WifiBrain, NoCardIsNoTrouble)
{
    WifiState sees;
    WifiBrain brain(nullptr, [&](const WifiState& state) { sees = state; });
    (void)brain.turn();
    brain.power(true);
    brain.join("x", Secret());
    brain.leave();
    brain.forget("x");
    EXPECT_FALSE(sees.card);
}

// ---- the radios ---------------------------------------------------------------------------------------

class RadioBox final : public RadioPort
{
public:
    explicit RadioBox(std::vector<Radio>& radios, bool lets = true)
        : m_radios(&radios)
        , m_lets(lets)
    {
    }
    std::optional<std::vector<Radio>> read() override { return *m_radios; }
    bool turn(RadioKind kind, bool on) override
    {
        for (Radio& radio : *m_radios)
        {
            if (m_lets && radio.kind == kind)
            {
                radio.on = on;
            }
        }
        return m_lets;
    }

private:
    std::vector<Radio>* m_radios;
    bool m_lets;
};

TEST(Radios, AirplaneModeComesBackAsItWas)
{
    std::vector<Radio> radios = {
        {RadioKind::Wifi, true}, {RadioKind::Bluetooth, false}, {RadioKind::Mobile, true}};
    RadioState sees;
    RadioBrain brain(std::make_unique<RadioBox>(radios), [&](const RadioState& state) { sees = state; });
    (void)brain.turn();
    EXPECT_TRUE(sees.airplane);
    EXPECT_FALSE(sees.airplaneOn);
    brain.airplane(true);
    (void)brain.turn();
    EXPECT_TRUE(sees.airplaneOn);
    brain.airplane(false);
    (void)brain.turn();
    EXPECT_FALSE(sees.airplaneOn);
    EXPECT_TRUE(radios[0].on);
    EXPECT_FALSE(radios[1].on) << "it was off before";
    EXPECT_TRUE(radios[2].on);
}

TEST(Radios, ADesktopWithBluetoothAloneHasNoAirplaneMode)
{
    std::vector<Radio> radios = {{RadioKind::Bluetooth, true}};
    RadioState sees;
    RadioBrain brain(std::make_unique<RadioBox>(radios, false),
                     [&](const RadioState& state) { sees = state; });
    (void)brain.turn();
    EXPECT_TRUE(sees.bluetooth);
    EXPECT_FALSE(sees.airplane);
    brain.bluetooth(false);
    (void)brain.turn();
    EXPECT_TRUE(sees.refused);
    EXPECT_TRUE(sees.bluetoothOn);
}

// ---- the light and the sound --------------------------------------------------------------------------

struct Lamp final : BrightnessPort
{
    explicit Lamp(std::optional<int>& light)
        : level(&light)
    {
    }
    std::optional<int> read() override { return *level; }
    bool set(int percent) override
    {
        *level = percent;
        return true;
    }
    std::optional<int>* level;
};

TEST(Brightness, IsSetWithinItsBoundsAndNotToldBack)
{
    std::optional<int> light = 40;
    std::vector<std::optional<int>> told;
    BrightnessBrain brain(std::make_unique<Lamp>(light),
                          [&](std::optional<int> now) { told.push_back(now); });
    (void)brain.turn();
    brain.set(150);
    EXPECT_EQ(light, 100);
    (void)brain.turn();
    (void)brain.turn();
    EXPECT_EQ(told.size(), 1U) << "the slider is there already";
    light.reset(); // the lid closed
    (void)brain.turn();
    ASSERT_EQ(told.size(), 2U);
    EXPECT_FALSE(told[1].has_value());
}

struct Plugs final : OutputPort
{
    std::vector<SoundOutput> outputs = {{L"a", "Speakers", OutputKind::Speakers, true},
                                        {L"b", "Headphones", OutputKind::Headphones, false}};
    bool lets = true;
    std::vector<SoundOutput> read() override { return outputs; }
    bool choose(const std::wstring& id) override
    {
        for (SoundOutput& output : outputs)
        {
            output.current = lets ? output.id == id : output.current;
        }
        return lets;
    }
};

TEST(Outputs, OneIsChosenAndARefusalIsSaid)
{
    auto port = std::make_unique<Plugs>();
    Plugs& plugs = *port;
    OutputState sees;
    OutputBrain brain(std::move(port), [&](const OutputState& state) { sees = state; });
    (void)brain.turn();
    brain.choose(L"b");
    (void)brain.turn();
    EXPECT_TRUE(sees.outputs[1].current);
    EXPECT_FALSE(sees.refused);
    plugs.lets = false;
    brain.choose(L"a");
    (void)brain.turn();
    EXPECT_TRUE(sees.refused);
}

#if defined(_WIN32)
// ---- the thread they run on ---------------------------------------------------------------------------

struct Counts
{
    std::atomic<int> turns = 0;
    std::atomic<int> last = 0;
    std::atomic<int> jobs = 0;
    std::atomic<bool> held = false;
    std::atomic<bool> gone = false;
};

struct CountingBrain
{
    explicit CountingBrain(Counts& counts)
        : m_counts(&counts)
    {
    }
    ~CountingBrain() { m_counts->gone = true; }
    CountingBrain(const CountingBrain&) = delete;
    CountingBrain& operator=(const CountingBrain&) = delete;
    CountingBrain(CountingBrain&&) = delete;
    CountingBrain& operator=(CountingBrain&&) = delete;
    std::chrono::milliseconds turn() const
    {
        ++m_counts->turns;
        return 20ms;
    }
    [[nodiscard]] bool busy() const { return m_counts->held; }
    void take(int value) const
    {
        m_counts->last = value;
        ++m_counts->jobs;
    }

private:
    Counts* m_counts;
};

bool soon(const std::function<bool()>& what)
{
    for (int i = 0; i < 300 && !what(); ++i)
    {
        std::this_thread::sleep_for(10ms);
    }
    return what();
}

TEST(Workbench, DoesTheLastOfManyAndGoesWhenNobodyLooks)
{
    static Counts counts; // the thread is nobody's: it may outlive a test that failed
    {
        Workbench<CountingBrain> bench(
            "test", [](const std::function<void()>&) { return std::make_unique<CountingBrain>(counts); });
        for (int i = 1; i <= 500; ++i)
        {
            bench.ask("slider", [i](CountingBrain& brain) { brain.take(i); });
        }
        EXPECT_TRUE(soon([] { return counts.last == 500; }));
        EXPECT_LT(counts.jobs, 400) << "a slider says many: not each one is done";
        EXPECT_TRUE(soon([] { return counts.turns > 5; }));
        counts.held = true;
    }
    std::this_thread::sleep_for(150ms);
    EXPECT_FALSE(counts.gone) << "it had something to finish";
    counts.held = false;
    EXPECT_TRUE(soon([] { return counts.gone.load(); }));
}

TEST(Workbench, WindowsAnswersOrSaysNothingOnAMachineWithoutTheHardware)
{
    static std::atomic<int> told = 0;
    Workbench<WifiBrain> wifi("wi-fi", [](std::function<void()> nudge) {
        return std::make_unique<WifiBrain>(makeWifiPort(std::move(nudge)),
                                           [](const WifiState&) { told |= 1; });
    });
    Workbench<RadioBrain> radios("radios", [](const std::function<void()>&) {
        return std::make_unique<RadioBrain>(makeRadioPort(), [](const RadioState&) { told |= 2; });
    });
    Workbench<BrightnessBrain> light("light", [](const std::function<void()>&) {
        return std::make_unique<BrightnessBrain>(makeBrightnessPort(), [](std::optional<int>) { told |= 4; });
    });
    Workbench<OutputBrain> outputs("outputs", [](const std::function<void()>&) {
        return std::make_unique<OutputBrain>(makeOutputPort(), [](const OutputState&) { told |= 8; });
    });
    for (int i = 0; i < 1500 && told != 15; ++i)
    {
        std::this_thread::sleep_for(10ms);
    }
    EXPECT_EQ(told, 15) << "each one says something, if only that there is none";
}
#endif

} // namespace
