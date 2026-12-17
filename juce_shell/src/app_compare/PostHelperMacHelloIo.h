#pragma once

#include "PostHelperPrivateHello.h"
#include <array>
#include <cerrno>
#include <chrono>
#include <poll.h>
#include <sys/socket.h>

namespace hypha::app_compare
{
// LOCAL, inherited endpoints only. Both peers run this on a control worker
// (never an audio callback). Partial transfers are bounded by one deadline.
template<std::size_t fixedBytes>
inline bool exchangePostHelperHelloBytes(int fd,
    std::array<std::uint8_t, fixedBytes>& bytes, bool reading,
    std::chrono::steady_clock::time_point deadline) noexcept
{
    std::size_t at = 0;
    while (at < bytes.size())
    {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0)
            return false;
        pollfd endpoint {fd, static_cast<short>(reading ? POLLIN : POLLOUT), 0};
        const auto ready = ::poll(&endpoint, 1, static_cast<int>(remaining));
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0 || (endpoint.revents & (POLLERR | POLLNVAL)) != 0)
            return false;
        if ((endpoint.revents & (reading ? POLLIN : POLLOUT)) == 0)
            return false;
        const auto count = reading
            ? ::recv(fd, bytes.data() + at, bytes.size() - at, MSG_DONTWAIT)
            : ::send(fd, bytes.data() + at, bytes.size() - at, MSG_DONTWAIT);
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (count <= 0)
            return false;
        at += static_cast<std::size_t>(count);
    }
    return std::chrono::steady_clock::now() < deadline;
}

inline constexpr auto postHelperHelloTimeout = std::chrono::milliseconds(1500);
}
