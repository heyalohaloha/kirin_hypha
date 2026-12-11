#pragma once
#include "PostHelperPrivateHello.h"

namespace hypha::app_compare
{
// One private, same-generation receipt after the native tap actually delivered
// a block. A confirmed picker, a requested start, and local format arithmetic
// cannot produce this fact. The receiver separately checks the selected PID.
struct PostHelperNativeReady
{
    std::uint32_t rateHz = 0, formatGeneration = 0, clockDomain = 0, channels = 0;
};
inline constexpr std::size_t postHelperNativeReadyBytes = 48;

constexpr bool validPostHelperNativeReady(PostHelperNativeReady ready) noexcept
{
    return (ready.rateHz == 44100 || ready.rateHz == 48000 || ready.rateHz == 96000)
        && ready.formatGeneration != 0 && ready.clockDomain != 0
        && (ready.channels == 1 || ready.channels == 2);
}

inline bool writePostHelperNativeReady(std::uint8_t* bytes, std::size_t count,
                                      PostHelperHello session, PostHelperNativeReady ready) noexcept
{
    using namespace kirin::app_compare::wire;
    if (! bytes || count != postHelperNativeReadyBytes || session.kind != PostHelperHelloKind::offer
        || ! allowedPostHelperHello(session) || ! validPostHelperNativeReady(ready))
        return false;
    bytes[0] = 'H'; bytes[1] = 'P'; bytes[2] = 'N'; bytes[3] = 'R';
    store16(bytes + 4, postHelperHelloVersion);
    store16(bytes + 6, 0);
    store64(bytes + 8, session.epoch);
    store64(bytes + 16, session.challengeLow);
    store64(bytes + 24, session.challengeHigh);
    store32(bytes + 32, ready.rateHz);
    store32(bytes + 36, ready.formatGeneration);
    store32(bytes + 40, ready.clockDomain);
    store32(bytes + 44, ready.channels);
    return true;
}

inline bool readPostHelperNativeReady(const std::uint8_t* bytes, std::size_t count,
                                     PostHelperHello session, PostHelperNativeReady& result) noexcept
{
    using namespace kirin::app_compare::wire;
    result = {};
    if (! bytes || count != postHelperNativeReadyBytes || session.kind != PostHelperHelloKind::offer
        || ! allowedPostHelperHello(session)
        || bytes[0] != 'H' || bytes[1] != 'P' || bytes[2] != 'N' || bytes[3] != 'R'
        || load16(bytes + 4) != postHelperHelloVersion || load16(bytes + 6) != 0
        || load64(bytes + 8) != session.epoch || load64(bytes + 16) != session.challengeLow
        || load64(bytes + 24) != session.challengeHigh)
        return false;
    const PostHelperNativeReady ready {
        load32(bytes + 32), load32(bytes + 36), load32(bytes + 40), load32(bytes + 44),
    };
    if (! validPostHelperNativeReady(ready))
        return false;
    result = ready;
    return true;
}
}
