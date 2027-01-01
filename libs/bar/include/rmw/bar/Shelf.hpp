#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace rmw::bar
{

// The order of a dock's icons: its pinned apps, and the other ones with a window open. Each goes wherever it
// is carried, to either side of any other. What stays from one day to the next is the order of the pinned
// ones and between which of them the open ones stand; where each open one stands is remembered while it is
// open. An icon is named by its app.
class Shelf
{
public:
    using Key = std::wstring;

    // The pinned ones, and how many of them come before the open ones. Another order than the one there is
    // was decided somewhere else: the open ones stand together again.
    void setPins(std::vector<Key> pins, std::size_t before);
    [[nodiscard]] const std::vector<Key>& pins() const noexcept { return m_pins; }
    [[nodiscard]] std::size_t before() const noexcept { return m_before; }

    // Everything that is there, in order: `open` are the apps with a window that are not pinned. A new one
    // comes after the other open ones.
    [[nodiscard]] std::vector<Key> arrange(const std::vector<Key>& open);
    // The open ones together where the pinned ones leave room for them (the bar's editor carries them as
    // one); where each was is not forgotten.
    [[nodiscard]] std::vector<Key> together(const std::vector<Key>& open) const;

    // Let go of at the place of `onto`. Whether the pins say something else now.
    bool carry(const Key& key, const Key& onto);
    // An open one is pinned, and a pinned one is not any more, where it stands.
    void pin(const Key& key);
    void unpin(const Key& key);

    // The order as it was last seen, for the dock that takes this one's place.
    [[nodiscard]] const std::vector<Key>& seen() const noexcept { return m_seen; }
    void remember(std::vector<Key> seen) { m_seen = std::move(seen); }

private:
    [[nodiscard]] bool isPin(const Key& key) const;
    // The pins as they stand in what is seen; and how many stand before the last open one, if there is any.
    void follow();
    [[nodiscard]] std::size_t beforeTheLast(std::size_t otherwise) const;

    std::vector<Key> m_pins;
    std::size_t m_before = 0;
    std::vector<Key> m_seen;
};

} // namespace rmw::bar
