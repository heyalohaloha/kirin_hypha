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
// Pump on the product control owner only. An idle channel is normal; a
// truncated command, EOF or changed parent is terminal. The authenticated
// epoch is fixed for the reader's entire lifetime.
class ProductControlClosePump final
{
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { idle, pending, closeRequested, lost };

    ProductControlClosePump(int endpoint, pid_t peer, PostHelperHello offer) noexcept
        : fd(endpoint), parent(peer), authenticated(offer) {}
    ProductControlClosePump(const ProductControlClosePump&) = delete;
    ProductControlClosePump& operator=(const ProductControlClosePump&) = delete;

    Result pollOnce() noexcept
    {
        if (terminal != Result::idle)
            return terminal;
        const auto now = Clock::now();
        if (authenticated.kind != PostHelperHelloKind::offer
            || ! allowedPostHelperHello(authenticated) || ! endpointCurrent()
            || (filled != 0 && now >= deadline))
            return finish(Result::lost);

        // A single nonblocking read per turn leaves time for AppKit and for
        // disarming capture. Never pass a partial frame to the decoder.
        const auto bytes = ::recv(fd, frame.data() + filled, frame.size() - filled, MSG_DONTWAIT);
        if (bytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return filled == 0 ? Result::idle : Result::pending;
        if (bytes <= 0 || ! endpointCurrent())
            return finish(Result::lost);
        if (filled == 0)
            deadline = now + postHelperHelloTimeout;
        if (Clock::now() >= deadline)
            return finish(Result::lost);
        filled += static_cast<std::size_t>(bytes);
        if (filled != frame.size())
            return Result::pending;
        return finish(acceptPostHelperPrivateClose(frame.data(), frame.size(), authenticated)
                      ? Result::closeRequested : Result::lost);
    }

private:
    bool endpointCurrent() const noexcept
    {
        return parent > 1 && ::getppid() == parent && HelperLive::validEndpoint(fd, parent);
    }

    Result finish(Result value) noexcept
    {
        frame.fill(0);
        filled = 0;
        terminal = value;
        return terminal;
    }

    const int fd;
    const pid_t parent;
    const PostHelperHello authenticated;
    std::array<std::uint8_t, postHelperHelloBytes> frame {};
    Clock::time_point deadline {};
    std::size_t filled = 0;
    Result terminal = Result::idle;
};

}
