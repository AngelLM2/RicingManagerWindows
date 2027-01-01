#include "Work.hpp"

#include "Disk.hpp"

#include "rmw/base/Log.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <wrl/implements.h>

#include <algorithm>
#include <format>
#include <set>

namespace rmw::files
{
namespace
{

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

// The person closed a question, or said no to it (sherrors.h: COPYENGINE_E_USER_CANCELLED, _E_CANCELLED).
bool saidNo(HRESULT result) noexcept
{
    return result == HRESULT_FROM_WIN32(ERROR_CANCELLED) || result == static_cast<HRESULT>(0x80270000) ||
           result == static_cast<HRESULT>(0x80270001) || result == E_ABORT;
}

std::wstring pathOf(IShellItem* item)
{
    wil::unique_cotaskmem_string path;
    return item != nullptr && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path
               ? std::wstring(path.get())
               : std::wstring();
}

std::vector<std::uint8_t> idOf(IShellItem* item)
{
    wil::unique_cotaskmem_ptr<ITEMIDLIST> id;
    if (item == nullptr || FAILED(SHGetIDListFromObject(item, wil::out_param(id))))
    {
        return {};
    }
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(id.get());
    return {bytes, bytes + ILGetSize(id.get())};
}

// Hears what became of each thing.
class Ear : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IFileOperationProgressSink>
{
public:
    Done done;
    bool failed = false;
    bool cancelled = false;
    std::set<std::wstring> asked; // what was asked for (pathKey): a folder tells of everything in it too

    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem* item, LPCWSTR, HRESULT result,
                                             IShellItem* made) override
    {
        // `item` may already say its new name: where it was is what the order said (carryOut).
        return note(result, pathOf(item), made);
    }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem* item, IShellItem*, LPCWSTR, HRESULT result,
                                           IShellItem* made) override
    {
        return note(result, pathOf(item), made);
    }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem* item, IShellItem*, LPCWSTR, HRESULT result,
                                           IShellItem* made) override
    {
        return note(result, pathOf(item), made);
    }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem* item, HRESULT result,
                                             IShellItem* made) override
    {
        if (FAILED(result))
        {
            return note(result, {}, nullptr);
        }
        std::wstring from = pathOf(item);
        if (!asked.contains(pathKey(from)))
        {
            return S_OK;
        }
        done.items.emplace_back(std::move(from), std::wstring());
        if (made != nullptr)
        {
            done.recycled.push_back(idOf(made));
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT result,
                                          IShellItem* made) override
    {
        return note(result, {}, made);
    }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }

private:
    HRESULT note(HRESULT result, std::wstring from, IShellItem* made)
    {
        if (FAILED(result))
        {
            (saidNo(result) ? cancelled : failed) = true;
        }
        // (A success that did nothing, as a name that was skipped, has nothing new to show.)
        else if (std::wstring to = pathOf(made);
                 !to.empty() && (asked.empty() || asked.contains(pathKey(from))))
        {
            done.items.emplace_back(std::move(from), std::move(to));
        }
        return S_OK;
    }
};

wil::com_ptr_nothrow<IShellItem> itemOf(const std::wstring& path)
{
    wil::com_ptr_nothrow<IShellItem> item;
    SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put()));
    return item;
}

// Runs one IFileOperation: `add` says what is in it.
template <class Add>
Outcome operate(Act act, HWND owner, DWORD flags, const std::vector<std::wstring>& asked, Add add)
{
    Outcome outcome;
    const auto ear = Make<Ear>();
    const auto operation = wil::CoCreateInstanceNoThrow<IFileOperation>(CLSID_FileOperation);
    DWORD cookie = 0;
    if (!operation || !ear)
    {
        outcome.failed = true;
        outcome.result = E_OUTOFMEMORY;
        return outcome;
    }
    for (const std::wstring& path : asked)
    {
        ear->asked.insert(pathKey(path));
    }
    HRESULT result = operation->SetOperationFlags(flags | FOFX_SHOWELEVATIONPROMPT | FOF_NOCONFIRMMKDIR);
    if (SUCCEEDED(result))
    {
        result = operation->Advise(ear.Get(), &cookie);
    }
    if (owner != nullptr)
    {
        operation->SetOwnerWindow(owner);
    }
    if (SUCCEEDED(result))
    {
        result = add(*operation.get());
    }
    if (SUCCEEDED(result))
    {
        result = operation->PerformOperations();
        operation->Unadvise(cookie);
    }
    BOOL aborted = FALSE;
    operation->GetAnyOperationsAborted(&aborted);
    outcome.done = std::move(ear->done);
    outcome.done.act = act;
    outcome.cancelled = ear->cancelled || aborted != FALSE || saidNo(result);
    outcome.failed = ear->failed || (FAILED(result) && !saidNo(result));
    outcome.result = result;
    return outcome;
}

// To the bin without a question, as Windows does; what the bin cannot take, Windows asks about before it is
// gone.
constexpr DWORD kToTheBin = FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING;

Outcome removeThem(const std::vector<std::wstring>& files, Act act, HWND owner)
{
    return operate(act, owner, act == Act::Recycle ? kToTheBin : FOF_WANTNUKEWARNING, files,
                   [&](IFileOperation& operation) {
                       HRESULT result = E_INVALIDARG;
                       for (const std::wstring& file : files)
                       {
                           const auto item = itemOf(file);
                           result = item ? operation.DeleteItem(item.get(), nullptr)
                                         : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
                           if (FAILED(result))
                           {
                               break; // one of them is not there: nothing is removed
                           }
                       }
                       return result;
                   });
}

Outcome carry(const std::vector<std::wstring>& files, const std::wstring& folder, Act act)
{
    const auto target = itemOf(folder);
    const bool here = std::ranges::any_of(files, [&](const std::wstring& file) {
        const auto parent = parentOf(file);
        return parent && samePath(*parent, folder);
    });
    // A copy beside itself takes another name, by itself.
    const DWORD flags = FOF_ALLOWUNDO | (here && act == Act::Copy ? FOF_RENAMEONCOLLISION : 0U);
    const bool renames = (flags & FOF_RENAMEONCOLLISION) != 0;
    const bool mixed = !renames && std::ranges::any_of(files, [&](const std::wstring& file) {
        return isThere(joined(folder, nameOf(file)));
    });
    Outcome outcome = operate(act, nullptr, flags, files, [&](IFileOperation& operation) {
        HRESULT result = target ? E_INVALIDARG : HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        for (const std::wstring& file : files)
        {
            if (!target)
            {
                break;
            }
            const auto item = itemOf(file);
            result = !item              ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
                     : act == Act::Move ? operation.MoveItem(item.get(), target.get(), nullptr, nullptr)
                                        : operation.CopyItem(item.get(), target.get(), nullptr, nullptr);
            if (FAILED(result))
            {
                break;
            }
        }
        return result;
    });
    outcome.done.mixed = mixed;
    return outcome;
}

Outcome makeLinks(const std::vector<std::wstring>& files, const std::wstring& folder)
{
    Outcome outcome;
    outcome.done.act = Act::Link;
    for (const std::wstring& file : files)
    {
        std::wstring at = joined(folder, nameOf(file) + L".lnk");
        std::erase(at, L'|');
        for (int i = 2; isThere(at) && i < 1'000; ++i)
        {
            at = joined(folder, std::format(L"{} ({}).lnk", nameOf(file), i));
        }
        const auto link = wil::CoCreateInstanceNoThrow<IShellLinkW>(CLSID_ShellLink);
        const auto save = link ? link.try_query<IPersistFile>() : nullptr;
        const HRESULT result =
            save && SUCCEEDED(link->SetPath(file.c_str())) ? save->Save(at.c_str(), TRUE) : E_FAIL;
        if (FAILED(result))
        {
            outcome.failed = true;
            outcome.result = result;
            continue;
        }
        SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, at.c_str(), nullptr);
        outcome.done.items.emplace_back(file, at);
    }
    return outcome;
}

Outcome rename(const std::wstring& file, const std::wstring& name, HWND owner)
{
    // Without the window of its progress: it came to the front for a moment, and took the keys typed then.
    Outcome outcome =
        operate(Act::Rename, owner, FOF_ALLOWUNDO | FOF_SILENT, {}, [&](IFileOperation& operation) {
            const auto item = itemOf(file);
            return item ? operation.RenameItem(item.get(), name.c_str(), nullptr)
                        : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        });
    for (auto& item : outcome.done.items)
    {
        item.first = file;
    }
    return outcome;
}

// Out of the Recycle Bin, each to where it was and under the name it had.
Outcome bringBack(const Done& done, HWND owner)
{
    return operate(Act::Undo, owner, FOF_ALLOWUNDO, {}, [&](IFileOperation& operation) {
        HRESULT result = E_INVALIDARG;
        for (std::size_t i = 0; i < done.items.size() && i < done.recycled.size(); ++i)
        {
            const std::wstring& was = done.items[i].first;
            const auto folder = itemOf(parentOf(was).value_or(L""));
            wil::com_ptr_nothrow<IShellItem> item;
            result =
                done.recycled[i].empty()
                    ? E_INVALIDARG
                    : SHCreateItemFromIDList(reinterpret_cast<PCIDLIST_ABSOLUTE>(done.recycled[i].data()),
                                             IID_PPV_ARGS(item.put()));
            if (SUCCEEDED(result))
            {
                result = folder ? operation.MoveItem(item.get(), folder.get(), nameOf(was).c_str(), nullptr)
                                : HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
            }
            if (FAILED(result))
            {
                break;
            }
        }
        return result;
    });
}

Outcome undo(const Done& done, HWND owner)
{
    Outcome outcome;
    outcome.done.act = Act::Undo;
    const auto add = [&](Outcome one) {
        outcome.failed = outcome.failed || one.failed;
        outcome.cancelled = outcome.cancelled || one.cancelled;
        outcome.result = one.failed ? one.result : outcome.result;
        for (auto& item : one.done.items)
        {
            outcome.done.items.push_back(std::move(item));
        }
    };
    std::vector<std::wstring> made;
    switch (done.act)
    {
    case Act::Recycle:
        add(bringBack(done, owner));
        break;
    case Act::Rename:
        for (const auto& [from, to] : done.items)
        {
            add(rename(to, nameOf(from), owner));
        }
        break;
    case Act::Move:
        for (const auto& [from, to] : done.items)
        {
            // Back to its folder, under the name it had (it may have got another on the way).
            const auto item = itemOf(to);
            const auto folder = itemOf(parentOf(from).value_or(L""));
            add(operate(Act::Move, nullptr, FOF_ALLOWUNDO, {}, [&](IFileOperation& operation) {
                return item && folder
                           ? operation.MoveItem(item.get(), folder.get(), nameOf(from).c_str(), nullptr)
                           : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            }));
        }
        break;
    case Act::Copy:
    case Act::Link:
    case Act::NewFolder:
        // What was made goes to the bin, not for good: something may have been put in it since.
        for (const auto& [from, to] : done.items)
        {
            made.push_back(to);
        }
        add(removeThem(made, Act::Recycle, owner));
        outcome.done.items.clear();
        break;
    case Act::Erase:
    case Act::Undo:
        outcome.failed = true;
        break;
    }
    return outcome;
}

} // namespace

Outcome carryOut(const Order& order)
{
    switch (order.act)
    {
    case Act::Copy:
    case Act::Move:
        return carry(order.files, order.folder, order.act);
    case Act::Link:
        return makeLinks(order.files, order.folder);
    case Act::Recycle:
    case Act::Erase:
        return removeThem(order.files, order.act, order.owner);
    case Act::Rename:
        return rename(order.files.empty() ? std::wstring() : order.files.front(), order.name, order.owner);
    case Act::NewFolder:
        return operate(order.act, order.owner, FOF_ALLOWUNDO | FOF_SILENT, {},
                       [&](IFileOperation& operation) {
                           const auto folder = itemOf(order.folder);
                           return folder ? operation.NewItem(folder.get(), FILE_ATTRIBUTE_DIRECTORY,
                                                             order.name.c_str(), nullptr, nullptr)
                                         : HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
                       });
    case Act::Undo:
        return undo(order.done, order.owner);
    }
    return {};
}

} // namespace rmw::files
