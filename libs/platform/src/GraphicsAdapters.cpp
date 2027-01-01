#include "rmw/platform/GraphicsAdapters.hpp"

#include "rmw/base/Utf.hpp"
#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <dxgi1_6.h>
#include <wil/com.h>

#include <array>
#include <string>
#include <string_view>

namespace rmw::platform
{
namespace
{

constexpr UINT kMostCards = 16;

domain::GraphicsCard describe(const DXGI_ADAPTER_DESC1& from)
{
    domain::GraphicsCard card;
    card.name = utf16To8Lossy(from.Description);
    // Some drivers leave spaces after the name.
    card.name.erase(card.name.find_last_not_of(' ') + 1);
    card.vendor = from.VendorId;
    card.device = from.DeviceId;
    card.subsystem = from.SubSysId;
    card.luid = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(from.AdapterLuid.HighPart)) << 32U) |
                from.AdapterLuid.LowPart;
    // (As the display of a PC without a card, Windows' own drawing does not say that it is software.)
    constexpr UINT kMicrosoft = 0x1414;
    constexpr UINT kBasicRender = 0x8C;
    card.software = (from.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 ||
                    (from.VendorId == kMicrosoft && from.DeviceId == kBasicRender);
    return card;
}

std::vector<domain::GraphicsCard> inOrder(IDXGIFactory6& factory, DXGI_GPU_PREFERENCE order)
{
    std::vector<domain::GraphicsCard> cards;
    for (UINT i = 0; i < kMostCards; ++i)
    {
        wil::com_ptr_nothrow<IDXGIAdapter1> adapter;
        DXGI_ADAPTER_DESC1 description{};
        if (FAILED(factory.EnumAdapterByGpuPreference(i, order, IID_PPV_ARGS(adapter.put()))))
        {
            break;
        }
        if (SUCCEEDED(adapter->GetDesc1(&description)))
        {
            cards.push_back(describe(description));
        }
    }
    return cards;
}

void addMadeUp(domain::GraphicsCards& cards)
{
    std::array<wchar_t, 512> names{};
    const DWORD length =
        GetEnvironmentVariableW(L"RMW_TEST_CARDS", names.data(), static_cast<DWORD>(names.size()));
    if (length == 0 || length >= names.size())
    {
        return;
    }
    std::string rest = utf16To8Lossy(std::wstring_view(names.data(), length));
    for (std::uint32_t n = 1; !rest.empty() && n < kMostCards; ++n)
    {
        const std::size_t end = rest.find('|');
        const domain::GraphicsCard card{rest.substr(0, end), 0xFFFE, n, 0, 0xFFFF'0000'0000'0000U + n, false};
        cards.fastest.insert(cards.fastest.begin(), card);
        cards.saving.push_back(card);
        rest = end == std::string::npos ? std::string() : rest.substr(end + 1);
    }
}

} // namespace

Result<domain::GraphicsCards> graphicsCards()
{
    wil::com_ptr_nothrow<IDXGIFactory6> factory;
    if (const HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(factory.put())); FAILED(hr))
    {
        return std::unexpected(hresultError(hr, "ask Windows for the graphics cards"));
    }
    domain::GraphicsCards cards{inOrder(*factory, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE),
                                inOrder(*factory, DXGI_GPU_PREFERENCE_MINIMUM_POWER)};
    addMadeUp(cards);
    return cards;
}

void ReleaseAdapter::operator()(IDXGIAdapter1* adapter) const noexcept
{
    adapter->Release();
}

Result<GraphicsAdapter> openGraphicsCard(std::uint64_t luid)
{
    wil::com_ptr_nothrow<IDXGIFactory4> factory;
    if (const HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(factory.put())); FAILED(hr))
    {
        return std::unexpected(hresultError(hr, "ask Windows for the graphics cards"));
    }
    const LUID which{static_cast<DWORD>(luid & 0xFFFF'FFFFU), static_cast<LONG>(luid >> 32U)};
    wil::com_ptr_nothrow<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapterByLuid(which, IID_PPV_ARGS(adapter.put()))))
    {
        return fail(ErrorCode::NotFound, "the graphics card is not there");
    }
    return GraphicsAdapter(adapter.detach());
}

} // namespace rmw::platform
