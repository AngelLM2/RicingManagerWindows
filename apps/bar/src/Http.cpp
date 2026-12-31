#include "Http.hpp"

#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <winhttp.h>

#include <format>

namespace rmw::barapp
{
namespace
{

constexpr std::size_t kMaxAnswer = std::size_t{1} << 20;
constexpr int kTimeoutMs = 12'000;

using Handle = wil::unique_any<HINTERNET, decltype(&WinHttpCloseHandle), WinHttpCloseHandle>;

} // namespace

std::optional<std::string> httpsGet(const wchar_t* host, const std::wstring& path, std::string_view what,
                                    unsigned long* answered)
{
    const Handle session(WinHttpOpen(L"RicingManager/3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session)
    {
        return std::nullopt;
    }
    WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    const Handle connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0));
    const Handle request(connection ? WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr,
                                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                         WINHTTP_FLAG_SECURE)
                                    : nullptr);
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!request ||
        WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                           0) == FALSE ||
        WinHttpReceiveResponse(request.get(), nullptr) == FALSE ||
        WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == FALSE ||
        status != HTTP_STATUS_OK)
    {
        log::info("{}: no answer ({}, {})", what, status, GetLastError());
        if (answered != nullptr)
        {
            *answered = status;
        }
        return std::nullopt;
    }
    std::string text;
    for (;;)
    {
        DWORD waiting = 0;
        if (WinHttpQueryDataAvailable(request.get(), &waiting) == FALSE)
        {
            return std::nullopt;
        }
        if (waiting == 0)
        {
            return text;
        }
        if (text.size() + waiting > kMaxAnswer)
        {
            return std::nullopt;
        }
        const std::size_t before = text.size();
        text.resize(before + waiting);
        DWORD read = 0;
        if (WinHttpReadData(request.get(), text.data() + before, waiting, &read) == FALSE)
        {
            return std::nullopt;
        }
        text.resize(before + read);
    }
}

std::wstring queryText(std::string_view text)
{
    std::string out;
    for (const char c : text)
    {
        const auto byte = static_cast<unsigned char>(c);
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9'))
        {
            out += c;
        }
        else
        {
            out += std::format("%{:02X}", static_cast<unsigned>(byte));
        }
    }
    return utf8To16Lossy(out);
}

} // namespace rmw::barapp
