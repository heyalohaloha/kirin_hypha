#pragma once
#include "ConfirmedBufferDoubt.h"
#include "ConfirmedDeviceBuffer.h"

namespace hypha::signal_product::confirmed_buffer
{
struct OfferScope
{
    Request request;
    Word clockEpoch {};
};
// The user names the buffer of one preparation. A stopped DAW may restart its
// clock, drop one block or hold a lock while the menu is open; none of these is
// another device buffer. A new preparation, rate or format is. The book checks
// the same preparation again on every later read, and nothing starts from here.
inline bool stillOffered (const OfferScope& offer, Word prepare, std::uint32_t rate,
                          std::uint8_t wrapper) noexcept
{
    const auto& l = offer.request;
    return offer.clockEpoch && l.post == 1 && l.prepare && l.prepare == prepare && l.rate && l.rate == rate
        && l.wrapper && l.wrapper == wrapper && l.pid
        && filled (l.project, sizeof (l.project)) && filled (l.instance, sizeof (l.instance))
        && filled (l.executable, sizeof (l.executable));
}
}
