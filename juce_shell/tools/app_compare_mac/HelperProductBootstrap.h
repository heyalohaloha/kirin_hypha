#pragma once

#include "../../src/app_compare/PostHelperMacHelloIo.h"
#include "HelperLive.h"
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace hypha::app_compare::mac
{
// A separate child-side bootstrap. It never parses QA's source PID or
// chooses/opens an audio device. A successful reply admits only the control
// connection; it does not grant permission or report audio.
inline bool matchProductBootstrapArguments(int argc, const char* const* argv) noexcept
{
    return argc == 3 && argv && argv[1] && argv[2]
        && std::strcmp(argv[1], "--product-private-fd") == 0
        && std::strcmp(argv[2], "3") == 0;
}

inline bool replyToProductBootstrap(int argc, const char* const* argv,
                                    PostHelperHello& accepted) noexcept
{
    accepted = {};
    constexpr int fd = 3;
    const auto parentPid = ::getppid();
    if (! matchProductBootstrapArguments(argc, argv) || parentPid <= 1
        || ! HelperLive::validEndpoint(fd, parentPid) || ::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0)
        return false;
    // MSG_DONTWAIT alone can still sleep in a large local send on macOS.
    const auto flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0)
        return false;
    const int noSignal = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal)) != 0)
        return false;
    std::array<std::uint8_t, postHelperHelloBytes> bytes {};
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + postHelperHelloTimeout;
    PostHelperHello offer {};
    if (! exchangePostHelperHelloBytes(fd, bytes, true, deadline)
        || ! readPostHelperHello(bytes.data(), bytes.size(), offer)
        || offer.kind != PostHelperHelloKind::offer || ::getppid() != parentPid)
        return false;
    auto reply = offer;
    reply.kind = PostHelperHelloKind::reply;
    if (! writePostHelperHello(bytes.data(), bytes.size(), reply)
        || ! exchangePostHelperHelloBytes(fd, bytes, false, deadline)
        || ::getppid() != parentPid)
        return false;
    accepted = offer;
    return true;
}
}
