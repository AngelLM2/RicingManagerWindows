#include "rmw/bar/PluginKeys.hpp"

#include <algorithm>

namespace rmw::bar
{

void PluginKeys::keep(std::size_t bar)
{
    std::erase_if(m_free, [bar](const PluginKey& one) { return one.bar == bar; });
}

std::string PluginKeys::take(std::string_view plugin, const domain::Value& config, std::size_t replaced,
                             std::string fresh)
{
    auto best = m_free.end();
    int most = 0;
    for (auto it = m_free.begin(); it != m_free.end(); ++it)
    {
        const int fits =
            it->plugin != plugin ? 0 : 1 + (it->config == config ? 1 : 0) + (it->bar == replaced ? 2 : 0);
        if (fits > most)
        {
            best = it;
            most = fits;
        }
    }
    if (best == m_free.end())
    {
        return fresh;
    }
    std::string key = std::move(best->key);
    m_free.erase(best);
    return key;
}

} // namespace rmw::bar
