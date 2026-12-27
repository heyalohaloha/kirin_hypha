#pragma once

#include "PostHelperPrivateHello.h"

namespace hypha::app_compare
{
// Only a termination message, never reuse this record for an audio command.
// Byte layout stays within the existing fixed-size private worker exchange.
inline bool writePostHelperPrivateClose(std::uint8_t* bytes, std::size_t count,
                                       PostHelperHello authenticated) noexcept
{
    if (authenticated.kind != PostHelperHelloKind::offer
        || ! writePostHelperHello(bytes, count, authenticated))
        return false;
    bytes[2] = 'C'; bytes[3] = 'L';
    return true;
}

inline bool acceptPostHelperPrivateClose(const std::uint8_t* bytes, std::size_t count,
                                        PostHelperHello authenticated) noexcept
{
    using namespace kirin::app_compare::wire;
    return authenticated.kind == PostHelperHelloKind::offer && allowedPostHelperHello(authenticated)
        && bytes && count == postHelperHelloBytes && bytes[0] == 'H' && bytes[1] == 'P'
        && bytes[2] == 'C' && bytes[3] == 'L'
        && load16(bytes + 4) == postHelperHelloVersion
        && load16(bytes + 6) == static_cast<std::uint16_t>(PostHelperHelloKind::offer)
        && load64(bytes + 8) == authenticated.epoch
        && load64(bytes + 16) == authenticated.challengeLow
        && load64(bytes + 24) == authenticated.challengeHigh;
}
}
