#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <map>

namespace hypha::watch
{
using ViewCodes = std::array<std::uint8_t, 4>;
enum class Cause : std::uint8_t { host, user, restore };
enum class CurrentAck : std::uint8_t { terminal = 0, confirmed = 1, contended = 2 };
static_assert (sizeof (CurrentAck) == 1);
struct Window
{
    std::uint64_t opened = 0;
    std::uint64_t touched = 0;
    ViewCodes codes {};
    Cause cause = Cause::host;
    bool blind = false;
    bool operator!= (const Window& other) const
    {
        return opened != other.opened || touched != other.touched || codes != other.codes
            || cause != other.cause || blind != other.blind;
    }
};

// Message thread only. Time is evidence for display, never the election order.
class Windows
{
public:
    std::uint64_t open (std::uint64_t at, ViewCodes codes, Cause cause = Cause::host, bool blind = false)
    {
        if (at == 0 || next == std::numeric_limits<std::uint64_t>::max())
            return 0;
        const auto id = ++next;
        visible.emplace (id, Row { { at, 0, codes, cause, blind }, 0 });
        return id;
    }

    bool touch (std::uint64_t id, std::uint64_t at)
    {
        const auto pos = visible.find (id);
        if (pos == visible.end() || at == 0 || order == std::numeric_limits<std::uint64_t>::max())
            return false;
        const auto before = latest();
        const bool changedOwner = selected() != pos;
        pos->second.order = ++order;
        pos->second.window.touched = at;
        if (changedOwner)
            pos->second.window.cause = Cause::user;
        return changedOwner || before != latest();
    }

    bool update (std::uint64_t id, ViewCodes codes, Cause cause = Cause::host, bool blind = false)
    {
        const auto pos = visible.find (id);
        if (pos == visible.end())
            return false;
        const auto before = latest();
        auto& window = pos->second.window;
        if (window.codes != codes || window.blind != blind || (cause == Cause::user && window.cause != cause))
        {
            window.codes = codes;
            window.cause = cause;
        }
        window.blind = blind;
        return before != latest();
    }

    bool close (std::uint64_t id)
    {
        const auto pos = visible.find (id);
        if (pos == visible.end())
            return false;
        const auto before = latest();
        const bool changedOwner = selected() == pos;
        visible.erase (pos);
        if (changedOwner && !visible.empty())
            visible.find (selected()->first)->second.window.cause = Cause::host;
        return changedOwner || before != latest();
    }

    std::uint64_t selectedId() const { const auto row = selected(); return row == visible.end() ? 0 : row->first; }

    Window own (std::uint64_t id) const
    {
        const auto row = visible.find (id);
        return row == visible.end() ? Window {} : row->second.window;
    }

    Window latest() const
    {
        const auto pos = selected();
        if (pos == visible.end())
            return {};
        auto row = pos->second.window;
        for (const auto& [id, item] : visible)
        {
            (void) id;
            row.blind = row.blind || item.window.blind;
        }
        if (row.blind)
            row.codes = {};
        return row;
    }

private:
    struct Row { Window window; std::uint64_t order; };
    std::map<std::uint64_t, Row>::const_iterator selected() const
    {
        auto best = visible.end();
        // When there has been no touch, the newest still-showing registration wins.
        for (auto it = visible.begin(); it != visible.end(); ++it)
            if (best == visible.end() || it->second.order >= best->second.order)
                best = it;
        return best;
    }
    std::map<std::uint64_t, Row> visible;
    std::uint64_t next = 0;
    std::uint64_t order = 0;
};
}
