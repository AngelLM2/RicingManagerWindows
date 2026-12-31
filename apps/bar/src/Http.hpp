#pragma once

#include "rmw/base/Log.hpp"

#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

// The little of the internet the widgets use: a question over HTTPS and its answer, on a thread of its own.
namespace rmw::barapp
{

// What came, or nothing (no network, or an answer that is not 200: `status` says which, 0 when none came).
// `what`: for the log.
[[nodiscard]] std::optional<std::string> httpsGet(const wchar_t* host, const std::wstring& path,
                                                  std::string_view what, unsigned long* status = nullptr);
// As a part of a query.
[[nodiscard]] std::wstring queryText(std::string_view text);

template <class Work>
void inBackground(std::string_view what, Work work)
{
    try
    {
        std::thread([work = std::move(work), what = std::string(what)]() mutable {
            try
            {
                work();
            }
            catch (const std::exception& e)
            {
                log::warn("{}: {}", what, e.what());
            }
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::warn("{}: no thread: {}", what, e.what());
    }
}

} // namespace rmw::barapp
