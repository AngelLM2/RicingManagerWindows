#include "Carry.hpp"

#include "rmw/base/Log.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wil/resource.h>

#include <ole2.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cstring>
#include <optional>

namespace rmw::files
{
namespace
{

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

CLIPFORMAT effectFormat() noexcept
{
    static const auto format = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
    return format;
}

// `bytes` in memory Windows can take.
HGLOBAL globalOf(const void* bytes, std::size_t size) noexcept
{
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (void* const to = memory != nullptr ? GlobalLock(memory) : nullptr)
    {
        std::memcpy(to, bytes, size);
        GlobalUnlock(memory);
    }
    return memory;
}

bool setEffect(IDataObject& data, DWORD effect) noexcept
{
    FORMATETC format{effectFormat(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = globalOf(&effect, sizeof(effect));
    if (medium.hGlobal == nullptr)
    {
        return false;
    }
    if (FAILED(data.SetData(&format, &medium, TRUE)))
    {
        GlobalFree(medium.hGlobal);
        return false;
    }
    return true;
}

std::optional<DWORD> effectIn(IDataObject& data) noexcept
{
    FORMATETC format{effectFormat(), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    wil::unique_stg_medium medium;
    if (FAILED(data.GetData(&format, &medium)) || medium.tymed != TYMED_HGLOBAL ||
        GlobalSize(medium.hGlobal) < sizeof(DWORD))
    {
        return std::nullopt;
    }
    DWORD effect = 0;
    if (const void* const from = GlobalLock(medium.hGlobal))
    {
        std::memcpy(&effect, from, sizeof(effect));
        GlobalUnlock(medium.hGlobal);
    }
    return effect;
}

DWORD effectOf(Drop drop) noexcept
{
    return drop == Drop::Copy   ? DROPEFFECT_COPY
           : drop == Drop::Move ? DROPEFFECT_MOVE
           : drop == Drop::Link ? DROPEFFECT_LINK
                                : DROPEFFECT_NONE;
}

class Source : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropSource>
{
public:
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escaped, DWORD keys) override
    {
        // The other button too: the person changed their mind.
        if (escaped != FALSE || (keys & MK_RBUTTON) != 0)
        {
            return DRAGDROP_S_CANCEL;
        }
        return (keys & MK_LBUTTON) == 0 ? DRAGDROP_S_DROP : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

class Target : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropTarget>
{
public:
    Target(HWND window, DropPlace place)
        : m_window(window)
        , m_place(std::move(place))
        , m_picture(wil::CoCreateInstanceNoThrow<IDropTargetHelper>(CLSID_DragDropHelper))
    {
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override
    {
        m_files = filesIn(data);
        return over(data, keys, at, effect, true);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD* effect) override
    {
        return over(nullptr, keys, at, effect, false);
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        m_files.clear();
        m_place.left();
        if (m_picture)
        {
            m_picture->DragLeave();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) override
    {
        if (effect == nullptr)
        {
            return E_POINTER;
        }
        POINT point{at.x, at.y};
        std::wstring folder;
        const files::Drop what = whatAt(keys, at, *effect, folder);
        if (m_picture)
        {
            m_picture->Drop(data, &point, *effect);
        }
        m_place.left();
        // Who gives them has nothing to do: a "moved" would have some programs delete theirs, and ours is
        // still to be done.
        *effect = what == files::Drop::Copy ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        if (what != files::Drop::None)
        {
            m_place.dropped(std::move(m_files), std::move(folder), what);
        }
        m_files.clear();
        return S_OK;
    }

private:
    files::Drop whatAt(DWORD keys, POINTL at, DWORD allowed, std::wstring& folder)
    {
        folder = m_files.empty() ? std::wstring() : m_place.at({at.x, at.y});
        return dropOn(m_files, folder,
                      {.control = (keys & MK_CONTROL) != 0,
                       .shift = (keys & MK_SHIFT) != 0,
                       .alt = (keys & MK_ALT) != 0},
                      {.copy = (allowed & DROPEFFECT_COPY) != 0,
                       .move = (allowed & DROPEFFECT_MOVE) != 0,
                       .link = (allowed & DROPEFFECT_LINK) != 0});
    }

    HRESULT over(IDataObject* data, DWORD keys, POINTL at, DWORD* effect, bool entering)
    {
        if (effect == nullptr)
        {
            return E_POINTER;
        }
        std::wstring folder;
        const files::Drop what = whatAt(keys, at, *effect, folder);
        *effect = effectOf(what);
        if (what == files::Drop::None)
        {
            m_place.left(); // nothing would happen there: nothing lights up
        }
        POINT point{at.x, at.y};
        if (m_picture && entering)
        {
            m_picture->DragEnter(m_window, data, &point, *effect);
        }
        else if (m_picture)
        {
            m_picture->DragOver(&point, *effect);
        }
        return S_OK;
    }

    HWND m_window;
    DropPlace m_place;
    wil::com_ptr_nothrow<IDropTargetHelper> m_picture; // what is carried, drawn under the pointer
    std::vector<std::wstring> m_files;
};

} // namespace

wil::com_ptr_nothrow<IDataObject> dataOf(const std::vector<std::wstring>& files)
{
    std::vector<wil::unique_cotaskmem_ptr<ITEMIDLIST>> owned;
    std::vector<PCIDLIST_ABSOLUTE> ids;
    for (const std::wstring& file : files)
    {
        wil::unique_cotaskmem_ptr<ITEMIDLIST> id;
        // (`id` holds it only once the whole of this is over: asked about in the same breath, it is empty.)
        const HRESULT found = SHParseDisplayName(file.c_str(), nullptr, wil::out_param(id), 0, nullptr);
        if (SUCCEEDED(found) && id)
        {
            ids.push_back(id.get());
            owned.push_back(std::move(id));
        }
    }
    wil::com_ptr_nothrow<IShellItemArray> items;
    wil::com_ptr_nothrow<IDataObject> data;
    if (!ids.empty() &&
        SUCCEEDED(SHCreateShellItemArrayFromIDLists(static_cast<UINT>(ids.size()), ids.data(), items.put())))
    {
        items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.put()));
    }
    return data;
}

std::vector<std::wstring> filesIn(IDataObject* data)
{
    std::vector<std::wstring> files;
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    wil::unique_stg_medium medium;
    if (data == nullptr || FAILED(data->GetData(&format, &medium)) || medium.tymed != TYMED_HGLOBAL)
    {
        return files;
    }
    const auto drop = static_cast<HDROP>(medium.hGlobal);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count && i < kFolderMaxEntries; ++i)
    {
        std::wstring file(DragQueryFileW(drop, i, nullptr, 0), L'\0');
        DragQueryFileW(drop, i, file.data(), static_cast<UINT>(file.size() + 1));
        // Another program's words: only a plain path goes on.
        if (auto path = plainPath(file))
        {
            files.push_back(std::move(*path));
        }
    }
    return files;
}

namespace
{

// The last one put there, for clipboardIsOurs().
wil::com_ptr_nothrow<IDataObject>& lastPut() noexcept
{
    static wil::com_ptr_nothrow<IDataObject> data;
    return data;
}

} // namespace

bool putOnClipboard(const std::vector<std::wstring>& files, bool cut)
{
    const auto data = dataOf(files);
    if (!data || !setEffect(*data.get(), cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY | DROPEFFECT_LINK) ||
        FAILED(OleSetClipboard(data.get())))
    {
        return false;
    }
    lastPut() = data;
    return true;
}

bool clipboardIsOurs() noexcept
{
    return lastPut() && OleIsCurrentClipboard(lastPut().get()) == S_OK;
}

OnClipboard takeFromClipboard()
{
    OnClipboard out;
    wil::com_ptr_nothrow<IDataObject> data;
    if (SUCCEEDED(OleGetClipboard(data.put())))
    {
        out.files = filesIn(data.get());
        const DWORD effect = effectIn(*data.get()).value_or(DROPEFFECT_COPY);
        out.cut = (effect & DROPEFFECT_MOVE) != 0 && (effect & DROPEFFECT_COPY) == 0;
    }
    return out;
}

bool clipboardHasFiles() noexcept
{
    return IsClipboardFormatAvailable(CF_HDROP) != FALSE;
}

void emptyClipboard() noexcept
{
    OleSetClipboard(nullptr);
}

bool putTextOnClipboard(const std::wstring& text)
{
    if (OpenClipboard(nullptr) == FALSE)
    {
        return false;
    }
    const auto close = wil::scope_exit([] { CloseClipboard(); });
    EmptyClipboard();
    const HGLOBAL memory = globalOf(text.c_str(), (text.size() + 1) * sizeof(wchar_t));
    if (memory == nullptr || SetClipboardData(CF_UNICODETEXT, memory) == nullptr)
    {
        GlobalFree(memory);
        return false;
    }
    return true; // it is Windows' now
}

void dragOut(HWND window, const std::vector<std::wstring>& files)
{
    const auto data = dataOf(files);
    const auto source = Make<Source>();
    if (!data || !source)
    {
        return;
    }
    DWORD effect = DROPEFFECT_NONE;
    const HRESULT result = SHDoDragDrop(window, data.get(), source.Get(),
                                        DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
    // (A target that answers "moved" and leaves the deleting to us: the files stay. Explorer moves by
    // itself.)
    log::info("files: carried {} out: {:#x}, effect {}", files.size(), static_cast<unsigned long>(result),
              effect);
}

bool registerDrop(HWND window, DropPlace place)
{
    RevokeDragDrop(window);
    const auto target = Make<Target>(window, std::move(place));
    return target && SUCCEEDED(RegisterDragDrop(window, target.Get()));
}

void unregisterDrop(HWND window) noexcept
{
    RevokeDragDrop(window);
}

} // namespace rmw::files
