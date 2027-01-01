#include "rmw/providers/Outputs.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wil/resource.h>

// The order matters: after windows.h, and before the keys, which are defined in this file alone.
// clang-format off
#include <initguid.h>
#include <propsys.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
// clang-format on

#include <algorithm>
#include <utility>

namespace rmw::providers
{
namespace
{

// Windows has no public way to say where the sound comes out: its own flyout, and every program that does it,
// calls this object of Core Audio's. It is not documented, so:
//   - only the one method is used, by its place in the table (the others are there to keep that place);
//   - it is asked for each time and let go: nothing of it is held;
//   - what it did is checked with the documented API. When Windows does not have it any more, or it did
//     nothing, choose() says no and the panel opens Windows' own page.
// The ids and the order of the methods have been the same from Windows 7 to 11.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) __declspec(novtable) PolicyConfig : IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE notOurs1() = 0;  // GetMixFormat
    virtual HRESULT STDMETHODCALLTYPE notOurs2() = 0;  // GetDeviceFormat
    virtual HRESULT STDMETHODCALLTYPE notOurs3() = 0;  // ResetDeviceFormat
    virtual HRESULT STDMETHODCALLTYPE notOurs4() = 0;  // SetDeviceFormat
    virtual HRESULT STDMETHODCALLTYPE notOurs5() = 0;  // GetProcessingPeriod
    virtual HRESULT STDMETHODCALLTYPE notOurs6() = 0;  // SetProcessingPeriod
    virtual HRESULT STDMETHODCALLTYPE notOurs7() = 0;  // GetShareMode
    virtual HRESULT STDMETHODCALLTYPE notOurs8() = 0;  // SetShareMode
    virtual HRESULT STDMETHODCALLTYPE notOurs9() = 0;  // GetPropertyValue
    virtual HRESULT STDMETHODCALLTYPE notOurs10() = 0; // SetPropertyValue
    virtual HRESULT STDMETHODCALLTYPE setDefaultEndpoint(PCWSTR id, ERole role) = 0;
};
constexpr CLSID kPolicyConfigClient = {
    0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};

constexpr UINT kMostOutputs = 16;

std::wstring idOf(IMMDevice& device)
{
    wil::unique_cotaskmem_string id;
    return SUCCEEDED(device.GetId(id.put())) && id ? std::wstring(id.get()) : std::wstring();
}

class CoreAudioOutputs final : public OutputPort
{
public:
    std::vector<SoundOutput> read() override
    {
        std::vector<SoundOutput> out;
        wil::com_ptr<IMMDeviceCollection> devices;
        UINT count = 0;
        if (!ready() || FAILED(m_devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.put())) ||
            FAILED(devices->GetCount(&count)))
        {
            return out;
        }
        const std::wstring current = currentId();
        for (UINT i = 0; i < std::min(count, kMostOutputs); ++i)
        {
            wil::com_ptr<IMMDevice> device;
            wil::com_ptr<IPropertyStore> properties;
            if (FAILED(devices->Item(i, device.put())) ||
                FAILED(device->OpenPropertyStore(STGM_READ, properties.put())))
            {
                continue;
            }
            SoundOutput output;
            output.id = idOf(*device);
            // "Speakers", "Headphones": as the person named it; what it is part of when it has no name.
            output.name = textOf(*properties, PKEY_Device_DeviceDesc);
            const std::string whole = textOf(*properties, PKEY_Device_FriendlyName);
            if (output.name.empty())
            {
                output.name = whole;
            }
            output.current = output.id == current;
            wil::unique_prop_variant shape;
            if (SUCCEEDED(properties->GetValue(PKEY_AudioEndpoint_FormFactor, shape.addressof())) &&
                shape.vt == VT_UI4)
            {
                output.kind = shape.ulVal == Headphones || shape.ulVal == Headset ? OutputKind::Headphones
                              : shape.ulVal == DigitalAudioDisplayDevice          ? OutputKind::Screen
                                                                                  : OutputKind::Speakers;
            }
            if (output.id.empty() || output.name.empty())
            {
                continue;
            }
            // Two "Speakers": each says what it is part of.
            for (std::size_t other = 0; other < out.size(); ++other)
            {
                if (out[other].name == output.name)
                {
                    out[other].name = m_whole[other];
                    output.name = whole;
                }
            }
            m_whole.resize(out.size());
            m_whole.push_back(whole);
            out.push_back(std::move(output));
        }
        m_whole.clear();
        return out;
    }

    bool choose(const std::wstring& id) override
    {
        // Only one that is there now.
        const auto outputs = read();
        if (std::ranges::find(outputs, id, &SoundOutput::id) == outputs.end())
        {
            return false;
        }
        wil::com_ptr<PolicyConfig> policy;
        if (const HRESULT hr = CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_INPROC_SERVER,
                                                IID_PPV_ARGS(policy.put()));
            FAILED(hr))
        {
            log::warn("sound: Windows does not let the output be chosen from here ({:#x})",
                      static_cast<unsigned>(hr));
            return false;
        }
        bool done = true;
        for (const ERole role : {eConsole, eMultimedia, eCommunications})
        {
            done = SUCCEEDED(policy->setDefaultEndpoint(id.c_str(), role)) && done;
        }
        if (!done || currentId() != id)
        {
            log::warn("sound: the output did not change");
            return false;
        }
        return true;
    }

private:
    static std::string textOf(IPropertyStore& properties, const PROPERTYKEY& key)
    {
        wil::unique_prop_variant value;
        return SUCCEEDED(properties.GetValue(key, value.addressof())) && value.vt == VT_LPWSTR &&
                       value.pwszVal != nullptr
                   ? utf16To8Lossy(value.pwszVal)
                   : std::string();
    }

    bool ready()
    {
        return m_devices || SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                                       CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_devices.put())));
    }

    std::wstring currentId()
    {
        wil::com_ptr<IMMDevice> device;
        return ready() && SUCCEEDED(m_devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put()))
                   ? idOf(*device)
                   : std::wstring();
    }

    wil::com_ptr<IMMDeviceEnumerator> m_devices;
    std::vector<std::string> m_whole; // the long names, while read() walks
};

} // namespace

std::unique_ptr<OutputPort> makeOutputPort()
{
    return std::make_unique<CoreAudioOutputs>();
}

} // namespace rmw::providers
