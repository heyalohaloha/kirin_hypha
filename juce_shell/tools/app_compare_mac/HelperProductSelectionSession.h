#pragma once

#include "HelperProductBootstrap.h"
#include "../../src/app_compare/PostHelperPrivateSelection.h"
#include "../../src/app_compare/PostHelperPrivateClose.h"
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
    enum class Result { idle, pending, ready, closeRequested, retired };

    HelperProductSelectionSession(int inheritedFd, pid_t parentPid, PostHelperHello offer) noexcept
        : fd(inheritedFd), parent(parentPid), session(offer), exchange(offer) {}
    HelperProductSelectionSession(const HelperProductSelectionSession&) = delete;
    HelperProductSelectionSession& operator=(const HelperProductSelectionSession&) = delete;

    bool reportSelection(PickerChosenSource&& chosen) noexcept
    {
        if (!shown || result != Result::idle || grant || ! endpointCurrent()
            || filled != 0 || ! chosen.hasSelection() || chosen.epoch != session.epoch || chosen.host != parent)
        {
            chosen.clear();
            retire();
            return false;
        }
        std::array<std::uint8_t, postHelperSelectionBytes> frame {};
        const auto p = chosen.selected;
        const PostHelperSelection facts {PostHelperSelectionKind::selected,
            static_cast<std::uint32_t>(p.pid), p.birthMicroseconds, p.birthSeconds, chosen.displayName};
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

    bool reportShown() noexcept
    {
        if (shown || result != Result::idle || grant || ! endpointCurrent()) return false;
        std::array<std::uint8_t,postHelperSelectionBytes> frame {};
        shown = writePostHelperSelection(frame.data(),frame.size(),session,{PostHelperSelectionKind::shown})
            && exchangePostHelperHelloBytes(fd,frame,false,Clock::now()+postHelperHelloTimeout) && endpointCurrent();
        return shown;
    }
    // A local cancellation is a terminal control fact, not a selection.
    // The parent still verifies the exact peer and private session.
    bool reportCancellation() noexcept
    {
        bool sent = false;
        if (result == Result::idle && ! grant && filled == 0 && endpointCurrent())
        {
            std::array<std::uint8_t, postHelperSelectionBytes> frame {};
            const auto deadline = Clock::now() + postHelperHelloTimeout;
            sent = writePostHelperSelection(frame.data(), frame.size(), session,
                       {PostHelperSelectionKind::cancelled})
                && exchangePostHelperHelloBytes(fd, frame, false, deadline) && endpointCurrent();
        }
        retire();
        return sent;
    }

    Result pollStart() noexcept
    {
        if (result == Result::retired || result == Result::closeRequested)
            return result;
        const auto now = Clock::now();
        if (! endpointCurrent() || (filled && now >= readDeadline))
            return retire();
        // The socket has exactly one reader in this phase. Read the header
        // first so a 32-byte close cannot wait for, or consume bytes from,
        // the 48-byte start record. A close can retire an unconfirmed choice.
        const auto n = ::recv(fd, incoming.data() + filled, expected - filled, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            return filled == 0 ? result : Result::pending;
        if (n <= 0 || ! endpointCurrent())
            return retire();
        if (! filled)
            readDeadline = now + postHelperHelloTimeout;
        if (Clock::now() >= readDeadline)
            return retire();
        filled += static_cast<std::size_t>(n);
        if (filled != expected)
            return Result::pending;
        if (expected == headerBytes)
        {
            if (incoming[0] != 'H' || incoming[1] != 'P')
                return retire();
            if (incoming[2] == 'C' && incoming[3] == 'L')
                expected = postHelperHelloBytes;
            else if (incoming[2] == 'S' && incoming[3] == 'L' && grant && result != Result::ready)
                expected = postHelperSelectionBytes;
            else
                return retire();
            return Result::pending;
        }
        if (expected == postHelperHelloBytes)
        {
            const bool authenticatedClose = acceptPostHelperPrivateClose(incoming.data(), filled, session);
            retire();
            if (authenticatedClose)
                result = Result::closeRequested;
            return result;
        }
        if (! exchange.start(incoming.data(), filled))
            return retire();
        incoming.fill(0);
        filled = 0;
        expected = headerBytes;
        return result = Result::ready;
    }

    PickerChosenSource takeStartGrant() noexcept
    {
        if (result != Result::ready || filled != 0 || ! grant || ! endpointCurrent())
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
    bool shown = false;
    std::optional<PickerChosenSource> grant;
    std::array<std::uint8_t, postHelperSelectionBytes> incoming {};
    static constexpr std::size_t headerBytes = 4;
    std::size_t filled = 0;
    std::size_t expected = headerBytes;
    Clock::time_point readDeadline {};
    Result result = Result::idle;
};
}
