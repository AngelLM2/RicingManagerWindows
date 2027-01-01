#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace rmw::providers
{

// Overwrites what is there. (Through volatile: the compiler may not leave it out because nobody reads it
// again.)
template <typename Char>
void wipe(Char* text, std::size_t length) noexcept
{
    volatile Char* at = text;
    for (std::size_t i = 0; i < length; ++i)
    {
        at[i] = Char{};
    }
}

// A password, or a text with one in it: gone from memory with its owner. Never written down, never logged.
// It is made once at its full length: a string that grows leaves copies behind.
template <typename Char>
class BasicSecret
{
public:
    BasicSecret() = default;
    explicit BasicSecret(std::basic_string_view<Char> text)
        : m_text(text)
    {
    }
    explicit BasicSecret(std::basic_string<Char>&& text) noexcept
        : m_text(std::move(text))
    {
        wipe(text.data(), text.size()); // a short one was copied, not moved
    }
    ~BasicSecret() { wipe(m_text.data(), m_text.size()); }
    BasicSecret(const BasicSecret&) = delete;
    BasicSecret& operator=(const BasicSecret&) = delete;
    BasicSecret(BasicSecret&& other) noexcept
        : m_text(std::move(other.m_text))
    {
        wipe(other.m_text.data(), other.m_text.size());
        other.m_text.clear();
    }
    BasicSecret& operator=(BasicSecret&& other) noexcept
    {
        if (this != &other)
        {
            wipe(m_text.data(), m_text.size());
            m_text = std::move(other.m_text);
            wipe(other.m_text.data(), other.m_text.size());
            other.m_text.clear();
        }
        return *this;
    }

    [[nodiscard]] std::basic_string_view<Char> view() const noexcept { return m_text; }
    [[nodiscard]] const Char* c_str() const noexcept { return m_text.c_str(); }
    [[nodiscard]] bool empty() const noexcept { return m_text.empty(); }

private:
    std::basic_string<Char> m_text;
};
using Secret = BasicSecret<char>;
using WideSecret = BasicSecret<wchar_t>;

} // namespace rmw::providers
