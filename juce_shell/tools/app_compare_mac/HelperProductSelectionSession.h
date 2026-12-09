#pragma once

#include "HelperProductBootstrap.h"
#include "../../src/app_compare/PostHelperPrivateSelection.h"
#include <optional>

namespace hypha::app_compare::mac
{
// Single authenticated product helper worker, not the picker or audio callback.
// The UI passes its one local token to this owner. There is no entry accepting
// only a PID/recent item, and the returned grant still requires OS admission.
class HelperProductSelectionSession final
{
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { idle, pending, ready, retired };

    HelperProductSelectionSession(int inheritedFd, pid_t parentPid, PostHelperHello offer) noexcept
        : fd(inheritedFd), parent(parentPid), session(offer), exchange(offer) {}
    HelperProductSelectionSession(const HelperProductSelectionSession&) = delete;
    HelperProductSelectionSession& operator=(const HelperProductSelectionSession&) = delete;

    bool reportSelection(PickerChosenSource&& chosen) noexcept
    {
        if (result != Result::idle || grant || ! endpointCurrent()
            || ! chosen.hasSelection() || chosen.epoch != session.epoch || chosen.host != parent)
        {
            chosen.clear();
            retire();
            return false;
        }
        std::array<std::uint8_t, postHelperSelectionBytes> frame {};
        const auto p = chosen.selected;
        const PostHelperSelection facts {PostHelperSelectionKind::selected,
            static_cast<std::uint32_t>(p.pid), p.birthMicroseconds, p.birthSeconds};
        PostHelperSelection recorded {};
        const auto deadline = Clock::now() + postHelperHelloTimeout;
        if (! writePostHelperSelection(frame.data(), frame.size(), session, facts)
            || ! exchange.select(frame.data(), frame.size(), recorded)
            || ! exchangePostHelperHelloBytes(fd, frame, false, deadline) || ! endpointCurrent())
        {
            chosen.clear();
            retire();
            return false;
        }
        grant.emplace(std::move(chosen));
        return true;
    }

    Result pollStart() noexcept
    {
        if (result == Result::retired)
            return result;
        const auto now = Clock::now();
        if (! endpointCurrent() || (filled && now >= readDeadline))
            return retire();
        if (! grant || result == Result::ready)
            return result;
        const auto n = ::recv(fd, incoming.data() + filled, incoming.size() - filled, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return filled == 0 ? Result::idle : Result::pending;
        if (n <= 0 || ! endpointCurrent())
            return retire();
        if (! filled)
            readDeadline = now + postHelperHelloTimeout;
        if (Clock::now() >= readDeadline)
            return retire();
        filled += static_cast<std::size_t>(n);
        if (filled != incoming.size())
            return Result::pending;
        if (! exchange.start(incoming.data(), filled))
            return retire();
        incoming.fill(0);
        filled = 0;
        return result = Result::ready;
    }

    PickerChosenSource takeStartGrant() noexcept
    {
        if (result != Result::ready || ! grant || ! endpointCurrent())
        {
            retire();
            return {};
        }
        PickerChosenSource selected(std::move(*grant));
        retire();
        return selected;
    }

    Result retire() noexcept
    {
        if (grant)
            grant->clear();
        grant.reset();
        incoming.fill(0);
        filled = 0;
        exchange.retire();
        return result = Result::retired;
    }

private:
    bool endpointCurrent() const noexcept
    {
        return session.kind == PostHelperHelloKind::offer && allowedPostHelperHello(session)
            && parent > 1 && ::getppid() == parent && HelperLive::validEndpoint(fd, parent);
    }

    const int fd;
    const pid_t parent;
    const PostHelperHello session;
    PostHelperSelectionExchange exchange;
    std::optional<PickerChosenSource> grant;
    std::array<std::uint8_t, postHelperSelectionBytes> incoming {};
    std::size_t filled = 0;
    Clock::time_point readDeadline {};
    Result result = Result::idle;
};
}
