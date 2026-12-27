#pragma once
#include <cstdint>
#include <cstring>

struct KirinHypha;
// 0: no identity to show. 1: read. 2: the engine is using it; ask again on the next tick.
extern "C" std::uint32_t kirin_hypha_signal_identity_read (KirinHypha*, char*, char*);

namespace hypha::signal_product
{
// Message thread. "In use for a moment" is not "gone": the caller waits as for a busy lock.
inline bool readSignalIdentity (KirinHypha* engine, char* project, char* instance, bool& busy) noexcept
{
    const auto state = kirin_hypha_signal_identity_read (engine, project, instance);
    if (state == 2) busy = true;
    return state == 1;
}
// The name read again later in the same tick. While it is in use the first reading stands; a
// name that is gone by now takes the first reading with it. `engine` is null when not locked.
// The buffer was not read. What was in use before stays in use; a lent name alone waits only where
// the endpoint may await its name (never a master, whose route was not confirmed in this tick).
constexpr bool busyWithoutBuffer (bool busy, bool nameLent, bool mayAwaitName) noexcept
{
    return busy || (nameLent && mayAwaitName);
}
// The name stays lent only while it is still in use: read, or gone, it is no longer lent.
template <typename Identity>
bool stillLent (bool lent, bool read, const Identity& identity) noexcept { return lent && ! read && *identity.instance; }
// `busy` may already say that something else was in use in this tick; reading the name keeps that.
template <typename Identity>
bool rereadSignalIdentity (KirinHypha* engine, bool locked, Identity& identity, bool& busy) noexcept
{
    decltype (identity.project) project {};
    decltype (identity.instance) instance {};
    bool inUse = ! locked;
    const bool read = engine != nullptr && readSignalIdentity (engine, project, instance, inUse);
    if (inUse) { busy = true; return false; }
    if (! read) busy = false;
    std::memcpy (identity.project, project, sizeof (project));
    std::memcpy (identity.instance, instance, sizeof (instance));
    return read;
}
}
