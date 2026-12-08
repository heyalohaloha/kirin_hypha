#pragma once
#include "../../src/HyphaAppCompareWire.h"
#include <array>

namespace hypha::app_compare::mac
{
namespace receipt_wire = kirin::app_compare::wire;

// Evaluate expiry before receiving queued confirmations. A receipt buffered
// during a run-loop stall cannot restart an already expired selection.
inline constexpr bool helperLeaseExpired(std::uint64_t now, std::uint64_t last) noexcept
{
    return now < last || now - last >= 1'000'000'000ULL;
}

// Framing follows the connection across selection generations.
class HelperAckFraming final
{
public:
    enum class Read { partial, complete, invalid };
    static constexpr auto payloadBytes = receipt_wire::headerBytes + receipt_wire::controlBytes;
    std::uint8_t* writeAt() noexcept { return buffer.data() + used; }
    std::size_t remaining() const noexcept { return rejected ? 0 : buffer.size() - used; }
    Read received(std::size_t n) noexcept
    {
        if (!n || n > remaining()) { rejected = true; return Read::invalid; }
        used += n;
        if (used >= 4 && receipt_wire::load32(buffer.data()) != payloadBytes)
        {
            rejected = true;
            return Read::invalid;
        }
        if (used != buffer.size()) return Read::partial;
        used = 0;
        return Read::complete;
    }
    const std::uint8_t* frame() const noexcept { return buffer.data() + 4; }
private:
    std::array<std::uint8_t, 4 + payloadBytes> buffer {};
    std::size_t used {};
    bool rejected {};
};

// Observations never start capture or extend its heartbeat, except for the
// explicit receipt acknowledgement. Direct playback restoration is a local
// device observation, not something the remote E sink can assert.
class HelperAckProof final
{
public:
    enum class Event { invalid, stale, receipt, eOutput, aRestored };
    using Identity = receipt_wire::Identity;
    void reset(Identity next) noexcept
    {
        identity = next;
        eConfirmed = aConfirmed = false;
    }

    Event accept(const receipt_wire::Control& c, bool started) noexcept
    {
        using namespace receipt_wire;
        if (c.event != ControlEvent::ack || c.ack == Ack::none)
            return Event::invalid;
        if (c.identity.sessionLow != identity.sessionLow || c.identity.sessionHigh != identity.sessionHigh
            || c.identity.generation != identity.generation
            || c.identity.formatGeneration != identity.formatGeneration)
            return Event::stale;
        switch (c.ack)
        {
            case Ack::received:
                return c.cause == Cause::none ? Event::receipt : Event::invalid;
            case Ack::eOutput:
                if (!started || c.cause != Cause::none || c.state != State::audioValid)
                    return Event::invalid;
                eConfirmed = true;
                aConfirmed = false;
                return Event::eOutput;
            case Ack::aRestored:
                if (!started || c.state == State::audioValid) return Event::invalid;
                eConfirmed = false;
                aConfirmed = true;
                return Event::aRestored;
            case Ack::none:
            case Ack::directRestored: // never promote a remote claim to a local playback observation
                return Event::invalid;
        }
        return Event::invalid;
    }

    void invalidate() noexcept { eConfirmed = aConfirmed = false; }
    bool confirmedE() const noexcept { return eConfirmed; }
    bool confirmedA() const noexcept { return aConfirmed; }
private:
    Identity identity {};
    bool eConfirmed = false, aConfirmed = false;
};
}
