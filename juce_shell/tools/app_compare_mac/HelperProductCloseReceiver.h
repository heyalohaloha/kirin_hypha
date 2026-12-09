#pragma once

#include "HelperProductEntry.h"
#include "../../src/app_compare/PostHelperPrivateClose.h"

namespace hypha::app_compare::mac
{
// One real bounded read/close stage. Deliberately not a full product
// receiver: no chooser, capture or app lifecycle while those are unwired.
// Only invoked from an authenticated control owner; additionally recheck
// the inherited parent's identity before and after the bounded read.
inline bool receiveProductPrivateClose(int fd, pid_t parent,
                                       PostHelperHello authenticated) noexcept
{
    if (parent <= 1 || ::getppid() != parent || ! HelperLive::validEndpoint(fd, parent))
        return false;
    std::array<std::uint8_t, postHelperHelloBytes> frame {};
    const auto deadline = std::chrono::steady_clock::now() + postHelperHelloTimeout;
    return exchangePostHelperHelloBytes(fd, frame, true, deadline)
        && acceptPostHelperPrivateClose(frame.data(), frame.size(), authenticated)
        && ::getppid() == parent && HelperLive::validEndpoint(fd, parent);
}
}
