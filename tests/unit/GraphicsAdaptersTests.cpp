#include "rmw/platform/GraphicsAdapters.hpp"

#include <gtest/gtest.h>

#include <windows.h>

#include <d3d11.h>
#include <dxgi1_6.h>
#include <wil/com.h>

#include <algorithm>

namespace
{

using namespace rmw;

TEST(GraphicsAdapters, EveryCardWindowsNamesOpensAndDraws)
{
    const auto cards = platform::graphicsCards();
    ASSERT_TRUE(cards.has_value()) << cards.error().toString();
    EXPECT_EQ(cards->fastest.size(), cards->saving.size());
    ASSERT_FALSE(cards->fastest.empty()) << "Windows' own drawing at least";
    for (const auto& card : cards->fastest)
    {
        EXPECT_FALSE(card.name.empty());
        EXPECT_EQ(card.software, card.name == "Microsoft Basic Render Driver") << card.name;
        const auto adapter = platform::openGraphicsCard(card.luid);
        ASSERT_TRUE(adapter.has_value()) << card.name;
        DXGI_ADAPTER_DESC1 description{};
        ASSERT_TRUE(SUCCEEDED((*adapter)->GetDesc1(&description)));
        EXPECT_EQ(description.DeviceId, card.device);
        // The way rmw-wallpaper makes it: the card itself, and "unknown".
        wil::com_ptr_nothrow<ID3D11Device> device;
        EXPECT_TRUE(SUCCEEDED(D3D11CreateDevice(adapter->get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                                D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                                D3D11_SDK_VERSION, device.put(), nullptr, nullptr)))
            << card.name;
    }
}

TEST(GraphicsAdapters, MadeUpCardsAreListedAndDoNotOpen)
{
    ASSERT_NE(SetEnvironmentVariableW(L"RMW_TEST_CARDS", L"Fast card|Small card"), FALSE);
    const auto cards = platform::graphicsCards();
    SetEnvironmentVariableW(L"RMW_TEST_CARDS", nullptr);
    ASSERT_TRUE(cards.has_value());
    const auto usable = domain::usableCards(cards->fastest);
    const auto made = std::ranges::find(usable, std::string("Fast card"), &domain::GraphicsCard::name);
    ASSERT_NE(made, usable.end());
    const auto chosen =
        domain::chooseCard(*cards, domain::namedCard(usable, static_cast<std::size_t>(made - usable.begin())));
    ASSERT_TRUE(chosen.card.has_value());
    EXPECT_FALSE(platform::openGraphicsCard(chosen.card->luid).has_value());
}

} // namespace
