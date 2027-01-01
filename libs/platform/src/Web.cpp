#include "rmw/platform/Web.hpp"

#include "rmw/base/Utf.hpp"
#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <wincred.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace rmw::platform
{
namespace
{

constexpr int kStepMs = 15'000;
constexpr std::size_t kPiece = std::size_t{16} << 10;
constexpr std::size_t kMostSecret = 1'024;

using Internet = wil::unique_any<HINTERNET, decltype(&WinHttpCloseHandle), WinHttpCloseHandle>;

std::wstring vaultName(std::string_view name)
{
    return L"RicingManagerWindows/" + utf8To16Lossy(name);
}

} // namespace

WebAnswer askWeb(const WebCall& call, std::size_t maxBytes)
{
    WebAnswer answer;
    const Internet session(WinHttpOpen(L"RicingManager", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session)
    {
        return answer;
    }
    WinHttpSetTimeouts(session.get(), kStepMs, kStepMs, kStepMs, kStepMs);
    const std::wstring host = utf8To16Lossy(call.host);
    const Internet connection(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    const std::wstring method = utf8To16Lossy(call.method);
    const std::wstring path = utf8To16Lossy(call.path);
    const Internet request(connection ? WinHttpOpenRequest(connection.get(), method.c_str(), path.c_str(), nullptr,
                                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           WINHTTP_FLAG_SECURE)
                                      : nullptr);
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; // a key is not taken anywhere else
    DWORD without = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!request ||
        WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never)) == FALSE ||
        WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without)) == FALSE)
    {
        return answer;
    }
    std::wstring headers;
    for (const std::string& header : call.headers)
    {
        headers += utf8To16Lossy(header) + L"\r\n";
    }
    const bool added = headers.empty() ||
                       WinHttpAddRequestHeaders(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
                                                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE) != FALSE;
    SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t)); // the key is in them
    if (!added)
    {
        return answer;
    }
    std::string body = call.body; // (WinHTTP wants it as if it would write in it)
    if (WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           body.empty() ? WINHTTP_NO_REQUEST_DATA : body.data(), static_cast<DWORD>(body.size()),
                           static_cast<DWORD>(body.size()), 0) == FALSE)
    {
        return answer;
    }
    answer.sent = true;
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (WinHttpReceiveResponse(request.get(), nullptr) == FALSE ||
        WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == FALSE)
    {
        return answer;
    }
    std::array<char, kPiece> piece{};
    while (true)
    {
        DWORD read = 0;
        if (WinHttpReadData(request.get(), piece.data(), static_cast<DWORD>(piece.size()), &read) == FALSE ||
            answer.body.size() + read > maxBytes)
        {
            answer.body.clear();
            return answer;
        }
        if (read == 0)
        {
            break;
        }
        answer.body.append(piece.data(), read);
    }
    answer.status = static_cast<int>(status);
    return answer;
}

Result<void> keepSecret(std::string_view name, std::string_view secret)
{
    if (secret.empty() || secret.size() > kMostSecret)
    {
        return fail(ErrorCode::InvalidArgument, "not something to keep");
    }
    std::wstring target = vaultName(name);
    std::wstring user = L"Ricing Manager";
    std::string bytes(secret);
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = target.data();
    credential.UserName = user.data();
    credential.CredentialBlob = reinterpret_cast<BYTE*>(bytes.data());
    credential.CredentialBlobSize = static_cast<DWORD>(bytes.size());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE; // this person's, on this PC only
    const bool kept = CredWriteW(&credential, 0) != FALSE;
    const DWORD error = kept ? ERROR_SUCCESS : GetLastError();
    wipe(bytes);
    if (!kept)
    {
        return std::unexpected(win32Error(error, "keep it in Windows' vault"));
    }
    return {};
}

std::optional<std::string> readSecret(std::string_view name)
{
    PCREDENTIALW found = nullptr;
    if (CredReadW(vaultName(name).c_str(), CRED_TYPE_GENERIC, 0, &found) == FALSE || found == nullptr)
    {
        return std::nullopt;
    }
    std::string secret(reinterpret_cast<const char*>(found->CredentialBlob), found->CredentialBlobSize);
    SecureZeroMemory(found->CredentialBlob, found->CredentialBlobSize);
    CredFree(found);
    return secret;
}

void dropSecret(std::string_view name) noexcept
{
    try
    {
        CredDeleteW(vaultName(name).c_str(), CRED_TYPE_GENERIC, 0);
    }
    catch (const std::exception&)
    {
        return; // no memory for its name: it stays
    }
}

void wipe(std::string& secret) noexcept
{
    SecureZeroMemory(secret.data(), secret.size());
    secret.clear();
}

// ---- the pipe

RawPipe::~RawPipe()
{
    close();
}

RawPipe::RawPipe(RawPipe&& other) noexcept
    : m_pipe(std::exchange(other.m_pipe, nullptr))
    , m_event(std::exchange(other.m_event, nullptr))
{
}

RawPipe& RawPipe::operator=(RawPipe&& other) noexcept
{
    if (this != &other)
    {
        close();
        m_pipe = std::exchange(other.m_pipe, nullptr);
        m_event = std::exchange(other.m_event, nullptr);
    }
    return *this;
}

void RawPipe::close() noexcept
{
    if (m_pipe != nullptr)
    {
        CancelIoEx(m_pipe, nullptr);
        CloseHandle(m_pipe);
        m_pipe = nullptr;
    }
    if (m_event != nullptr)
    {
        CloseHandle(m_event);
        m_event = nullptr;
    }
}

std::optional<RawPipe> RawPipe::open(const std::wstring& name)
{
    RawPipe pipe;
    // (Whoever serves it may know who we are, and not act as us.)
    const HANDLE handle = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }
    pipe.m_pipe = handle;
    pipe.m_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ULONG server = 0;
    DWORD its = 0;
    DWORD ours = 0;
    if (pipe.m_event == nullptr || GetNamedPipeServerProcessId(handle, &server) == FALSE ||
        ProcessIdToSessionId(server, &its) == FALSE || ProcessIdToSessionId(GetCurrentProcessId(), &ours) == FALSE ||
        its != ours)
    {
        return std::nullopt;
    }
    return pipe;
}

bool RawPipe::write(std::string_view bytes, std::chrono::milliseconds timeout)
{
    OVERLAPPED work{};
    work.hEvent = m_event;
    ResetEvent(m_event);
    DWORD written = 0;
    if (WriteFile(m_pipe, bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &work) == FALSE)
    {
        if (GetLastError() != ERROR_IO_PENDING)
        {
            return false;
        }
        if (WaitForSingleObject(m_event, static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
        {
            CancelIoEx(m_pipe, &work);
            GetOverlappedResult(m_pipe, &work, &written, TRUE); // `work` is ours again
            return false;
        }
    }
    return GetOverlappedResult(m_pipe, &work, &written, TRUE) != FALSE && written == bytes.size();
}

std::optional<std::string> RawPipe::read(std::chrono::milliseconds timeout, void* wake)
{
    std::array<char, 4'096> piece{};
    OVERLAPPED work{};
    work.hEvent = m_event;
    ResetEvent(m_event);
    DWORD read = 0;
    if (ReadFile(m_pipe, piece.data(), static_cast<DWORD>(piece.size()), nullptr, &work) == FALSE)
    {
        if (GetLastError() != ERROR_IO_PENDING)
        {
            return std::nullopt;
        }
        const std::array<HANDLE, 2> handles = {m_event, wake};
        if (WaitForMultipleObjects(wake != nullptr ? 2 : 1, handles.data(), FALSE,
                                   static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
        {
            CancelIoEx(m_pipe, &work);
            // (It may have come at the last moment: then it counts.)
            if (GetOverlappedResult(m_pipe, &work, &read, TRUE) == FALSE)
            {
                return GetLastError() == ERROR_OPERATION_ABORTED ? std::optional(std::string()) : std::nullopt;
            }
            return std::string(piece.data(), read);
        }
    }
    if (GetOverlappedResult(m_pipe, &work, &read, TRUE) == FALSE || read == 0)
    {
        return std::nullopt;
    }
    return std::string(piece.data(), read);
}

} // namespace rmw::platform
