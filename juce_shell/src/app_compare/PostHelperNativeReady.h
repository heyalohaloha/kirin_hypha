#pragma once
#include "PostHelperPrivateHello.h"
#include <array>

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

// A refusal replaces (never follows) the first receipt. Same size, distinct
// magic, zero padding. Only the authenticated private start exchange reads it.
enum class NativeRefusal : std::uint16_t { invalid, permission, startFailure, captureUnavailable };
using NativeReceipt = std::array<std::uint8_t, postHelperNativeReadyBytes>;

inline bool writeNativeRefusal(NativeReceipt& bytes, PostHelperHello offer, NativeRefusal reason) noexcept
{
    bytes.fill(0);
    if (offer.kind != PostHelperHelloKind::offer || reason < NativeRefusal::permission
        || reason > NativeRefusal::captureUnavailable
        || ! writePostHelperHello(bytes.data(), postHelperHelloBytes, offer))
        return false;
    bytes[2] = 'N'; bytes[3] = 'F';
    kirin::app_compare::wire::store16(bytes.data() + 32, static_cast<std::uint16_t>(reason));
    return true;
}

inline NativeRefusal readNativeRefusal(const NativeReceipt& bytes, PostHelperHello offer) noexcept
{
    const auto reason = static_cast<NativeRefusal>(kirin::app_compare::wire::load16(bytes.data() + 32));
    NativeReceipt expected {};
    return writeNativeRefusal(expected, offer, reason) && expected == bytes ? reason : NativeRefusal::invalid;
}

// A receipt starts with 'H'. Four zero bytes before it are the helper's alive mark.
inline bool takePostHelperAliveMark(NativeReceipt& bytes, std::size_t& filled) noexcept
{
    if (filled < 4 || bytes[0] || bytes[1] || bytes[2] || bytes[3]) return false;
    for (std::size_t i = 4; i < filled; ++i) bytes[i - 4] = bytes[i];
    filled -= 4;
    return true;
}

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
