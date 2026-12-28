#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <algorithm>
namespace hypha::signal_product
{
// Message-thread registry evidence only. A rejected endpoint gains no
// lease. Do not disclose identities; the exact selected PRE can get a hint.
class BuildMismatchNotice
{
    struct Seen { std::array<char,65> project {}, instance {}; std::uint64_t at {}; };
    std::array<Seen,32> entries {};
    static bool matches (const Seen& x, std::string_view p, std::string_view i) noexcept
    { return x.at && p == x.project.data() && i == x.instance.data(); }
public:
    void clear (std::string_view p, std::string_view i) noexcept
    { for (auto& x : entries) if (matches (x,p,i)) x = {}; }
    void remember (std::string_view p, std::string_view i, std::uint64_t now) noexcept
    {
        if (! now || p.empty() || i.empty() || p.size() > 64 || i.size() > 64) return;
        clear (p,i);
        auto* x = &*std::min_element (entries.begin(), entries.end(),
            [] (const auto& a, const auto& b) { return a.at < b.at; });
        *x = {}; std::copy (p.begin(),p.end(),x->project.begin());
        std::copy (i.begin(),i.end(),x->instance.begin()); x->at = now;
    }
    bool recent (std::string_view p, std::string_view i, std::uint64_t now) const noexcept
    {
        for (const auto& x : entries)
            if (matches (x,p,i) && now >= x.at && now-x.at < 20000000000ULL) return true;
        return false;
    }
};
}
