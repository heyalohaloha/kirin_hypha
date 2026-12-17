#pragma once

#include "../HyphaAppCompareWire.h"
#include <cstddef>
#include <cstdint>

namespace hypha::app_compare
{
// The separate product-only hello does not alter the existing audio/QA ABI.
// Only a private inherited endpoint is supported; a matching hello is NOT
// a replacement for the owner's actual running-child code check.
enum class PostHelperHelloKind : std::uint16_t { offer = 1, reply = 2 };
struct PostHelperHello
{
    PostHelperHelloKind kind {};
    std::uint64_t epoch = 0, challengeLow = 0, challengeHigh = 0;
};
inline constexpr std::size_t postHelperHelloBytes = 32;
inline constexpr std::uint16_t postHelperHelloVersion = 1;

inline bool allowedPostHelperHello(PostHelperHello hello) noexcept
{
    return (hello.kind == PostHelperHelloKind::offer || hello.kind == PostHelperHelloKind::reply)
        && hello.epoch != 0 && (hello.challengeLow | hello.challengeHigh) != 0;
}

inline bool writePostHelperHello(std::uint8_t* bytes, std::size_t count, PostHelperHello hello) noexcept
{
    using namespace kirin::app_compare::wire;
    if (! bytes || count != postHelperHelloBytes || ! allowedPostHelperHello(hello))
        return false;
    bytes[0] = 'H'; bytes[1] = 'P'; bytes[2] = 'A'; bytes[3] = 'P';
    store16(bytes + 4, postHelperHelloVersion);
    store16(bytes + 6, static_cast<std::uint16_t>(hello.kind));
    store64(bytes + 8, hello.epoch);
    store64(bytes + 16, hello.challengeLow);
    store64(bytes + 24, hello.challengeHigh);
    return true;
}

inline bool readPostHelperHello(const std::uint8_t* bytes, std::size_t count, PostHelperHello& result) noexcept
{
    using namespace kirin::app_compare::wire;
    result = {};
    if (! bytes || count != postHelperHelloBytes || bytes[0] != 'H' || bytes[1] != 'P'
        || bytes[2] != 'A' || bytes[3] != 'P' || load16(bytes + 4) != postHelperHelloVersion)
        return false;
    const PostHelperHello hello {static_cast<PostHelperHelloKind>(load16(bytes + 6)),
        load64(bytes + 8), load64(bytes + 16), load64(bytes + 24)};
    if (! allowedPostHelperHello(hello))
        return false;
    result = hello;
    return true;
}

// The owner must check its process identity evidence at the time of admission.
// Never pass a PID or a boolean reported by the helper as that evidence.
inline bool admitPostHelperHello(PostHelperHello offer, PostHelperHello reply,
                                 bool ownerVerifiedRunningChild) noexcept
{
    return ownerVerifiedRunningChild && allowedPostHelperHello(offer) && allowedPostHelperHello(reply)
        && offer.kind == PostHelperHelloKind::offer && reply.kind == PostHelperHelloKind::reply
        && offer.epoch == reply.epoch && offer.challengeLow == reply.challengeLow
        && offer.challengeHigh == reply.challengeHigh;
}
}
