#pragma once

#include "PostHelperPrivateHello.h"
#include <limits>
#include <array>
#include <algorithm>

namespace hypha::app_compare
{
// Authenticated private control only. The child reports a locally confirmed
// picker identity; the parent start message names no application at all.
// Neither message is operating-system consent or proof of a current frame.
enum class PostHelperSelectionKind : std::uint16_t { selected = 1, start = 2, cancelled = 3, shown = 4 };

struct PostHelperSelection
{
    PostHelperSelectionKind kind {};
    std::uint32_t pid = 0, birthMicros = 0;
    std::uint64_t birthSeconds = 0;
    std::array<char,192> displayName {}; // display only, never selection authority
};

inline constexpr std::size_t postHelperSelectionBytes = 48 + 192;

constexpr bool validPostHelperSelection(PostHelperSelection event) noexcept
{
    bool ended=false;
    for (unsigned char c:event.displayName)
    {
        if (c==0) ended=true;
        else if (ended || c<32 || c==127) return false;
    }
    if (!ended) return false;
    if (event.kind == PostHelperSelectionKind::selected)
        return event.pid > 1 && event.pid <= std::numeric_limits<int>::max()
            && event.birthSeconds != 0 && event.birthMicros < 1'000'000 && event.displayName[0] != 0;
    return (event.kind == PostHelperSelectionKind::start || event.kind == PostHelperSelectionKind::cancelled || event.kind == PostHelperSelectionKind::shown)
        && event.pid == 0 && event.birthSeconds == 0 && event.birthMicros == 0 && event.displayName[0] == 0;
}

inline bool writePostHelperSelection(std::uint8_t* bytes, std::size_t count,
                                     PostHelperHello session, PostHelperSelection event) noexcept
{
    using namespace kirin::app_compare::wire;
    if (! bytes || count != postHelperSelectionBytes || session.kind != PostHelperHelloKind::offer
        || ! allowedPostHelperHello(session) || ! validPostHelperSelection(event))
        return false;
    bytes[0] = 'H'; bytes[1] = 'P'; bytes[2] = 'S'; bytes[3] = 'L';
    store16(bytes + 4, postHelperHelloVersion);
    store16(bytes + 6, static_cast<std::uint16_t>(event.kind));
    store64(bytes + 8, session.epoch);
    store64(bytes + 16, session.challengeLow);
    store64(bytes + 24, session.challengeHigh);
    store32(bytes + 32, event.pid);
    store32(bytes + 36, event.birthMicros);
    store64(bytes + 40, event.birthSeconds);
    std::copy(event.displayName.begin(),event.displayName.end(),bytes+48);
    return true;
}

inline bool readPostHelperSelection(const std::uint8_t* bytes, std::size_t count,
                                   PostHelperHello session, PostHelperSelectionKind expected,
                                   PostHelperSelection& event) noexcept
{
    using namespace kirin::app_compare::wire;
    event = {};
    if (! bytes || count != postHelperSelectionBytes || session.kind != PostHelperHelloKind::offer
        || ! allowedPostHelperHello(session)
        || bytes[0] != 'H' || bytes[1] != 'P' || bytes[2] != 'S' || bytes[3] != 'L'
        || load16(bytes + 4) != postHelperHelloVersion
        || load16(bytes + 6) != static_cast<std::uint16_t>(expected)
        || load64(bytes + 8) != session.epoch || load64(bytes + 16) != session.challengeLow
        || load64(bytes + 24) != session.challengeHigh)
        return false;
    PostHelperSelection candidate {expected, load32(bytes + 32), load32(bytes + 36), load64(bytes + 40)};
    std::copy(bytes+48,bytes+count,candidate.displayName.begin());
    if (! validPostHelperSelection(candidate))
        return false;
    event = candidate;
    return true;
}

// Even on a valid stream, accept a selection and its separate start only
// once. Re-selecting requires a fresh verified lifetime, not a reset here.
class PostHelperSelectionExchange final
{
public:
    explicit PostHelperSelectionExchange(PostHelperHello session) noexcept : offer(session) {}
    PostHelperSelectionExchange(const PostHelperSelectionExchange&) = delete;
    PostHelperSelectionExchange& operator=(const PostHelperSelectionExchange&) = delete;

    bool select(const std::uint8_t* bytes, std::size_t size, PostHelperSelection& selected) noexcept
    {
        selected = {};
        if (phase != Phase::pending || ! readPostHelperSelection(bytes, size, offer,
                                       PostHelperSelectionKind::selected, selected))
            return false;
        phase = Phase::selected;
        return true;
    }

    bool start(const std::uint8_t* bytes, std::size_t size) noexcept
    {
        PostHelperSelection message {};
        if (phase != Phase::selected || ! readPostHelperSelection(bytes, size, offer,
                                       PostHelperSelectionKind::start, message))
            return false;
        phase = Phase::started;
        return true;
    }

    void retire() noexcept { phase = Phase::retired; }
private:
    enum class Phase { pending, selected, started, retired };
    const PostHelperHello offer;
    Phase phase = Phase::pending;
};
}
