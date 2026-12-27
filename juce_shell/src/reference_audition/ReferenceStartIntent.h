#pragma once

#include "ReferenceSessionTypes.h"
#include <cstdint>

namespace hypha::reference_audition
{
// Non-RT only, serialized by the comparison controller. A request has no
// assignment or output authority until the existing renderer admits a trial.
class ReferenceStartIntent
{
public:
    using Id = std::uint64_t;
    static constexpr Id maxId = (Id { 1 } << 63) - 1; // The inherited Version state uses the high bit.
    enum class Phase { none, waiting, committing, running };
    enum class Kind { none, audition, versionBlind };
    enum class Reason { none, stopped, noHeartbeat, positionUnknown, outside, preparing, transient, refused };
    enum class Result { started, retryPages, waitStopped, waitPosition, waitOutside, refused };
    struct Identity
    {
        Id editor = 0, sourceSelection = 0, restore = 0, safety = 0, offline = 0;
        bool operator== (const Identity& rhs) const noexcept
        {
            return editor == rhs.editor && sameSourceAndSafety (rhs);
        }
        bool sameSourceAndSafety (const Identity& rhs) const noexcept
        {
            return sourceSelection == rhs.sourceSelection
                && restore == rhs.restore && safety == rhs.safety && offline == rhs.offline;
        }
    };
    struct Press { Identity identity {}; Id window = 0, queued = 0; ReferenceBlindApproval shownApproval {}; };
    struct View
    {
        Id id = 0;
        Phase phase = Phase::none;
        Reason reason = Reason::none;
        ReferenceSessionIdentity trial {};
        Kind kind = Kind::none;
        int slot = 0;
    };
    struct Readiness
    {
        Identity identity;
        bool editorCurrent = false, fresh = false, playing = false, positionKnown = false;
        bool inside = false, buffered = false, canStart = false;
    };
    View view() const noexcept { return state; }
    Id arm (Identity identity, bool admitted) noexcept
    {
        return reserve (Kind::versionBlind, 1, identity, admitted);
    }
    Id reserveAudition (int slot, Identity identity, bool admitted) noexcept
    {
        return reserve (Kind::audition, slot, identity, admitted);
    }
    // A normal V wait can transfer their single slot to Blind, but only if
    // the exact accepted V is still held. A C/B wait is never consumed.
    Id inheritVersionWait (Id previous, Identity identity, bool admitted) noexcept
    {
        if (!admitted || !previous || previous != state.id
            || state.kind != Kind::audition || state.slot != 1
            || state.phase != Phase::waiting || !identity.sameSourceAndSafety (owner)
            || !validIdentity (Kind::versionBlind, identity)) return 0;
        return publish (Kind::versionBlind, 1, identity);
    }
    bool renewAuditionSafety (Id id, Identity observed) noexcept
    {
        if (id == 0 || state.id != id || state.kind != Kind::audition || state.phase != Phase::waiting
            || observed.sourceSelection != owner.sourceSelection || observed.restore != owner.restore
            || observed.offline != owner.offline || observed.safety < owner.safety) return false;
        owner.safety = observed.safety;
        return true;
    }
    bool isWaiting() const noexcept { return state.phase == Phase::waiting || state.phase == Phase::committing; }
    // Returns a request ID only once until a typed outcome is reported. The
    // caller revalidates under its transaction immediately before starting.
    Id prepare (const Readiness& now) noexcept
    {
        if (state.phase != Phase::waiting) return 0;
        const bool current = state.kind == Kind::versionBlind ? now.editorCurrent && now.identity == owner
            : now.identity.sameSourceAndSafety (owner);
        if (!current) { end (state.id); return 0; }
        if (!now.fresh) { state.reason = Reason::noHeartbeat; return 0; }
        if (!now.playing) { state.reason = Reason::stopped; return 0; }
        if (!now.positionKnown) { state.reason = Reason::positionUnknown; return 0; }
        if (!now.inside) { state.reason = Reason::outside; return 0; }
        if (!now.buffered || !now.canStart) { state.reason = Reason::preparing; return 0; }
        state.phase = Phase::committing;
        state.reason = Reason::none;
        return state.id;
    }
    bool complete (Id id, Result outcome, ReferenceSessionIdentity trial, const Identity& observed) noexcept
    {
        if (state.id != id || state.phase != Phase::committing) return false;
        const bool current = state.kind == Kind::versionBlind ? observed == owner : observed.sameSourceAndSafety (owner);
        if (!current || outcome == Result::refused) { end (id); return false; }
        if (outcome != Result::started)
        {
            state.phase = Phase::waiting;
            state.reason = outcome == Result::waitStopped ? Reason::stopped : outcome == Result::waitPosition
                ? Reason::positionUnknown : outcome == Result::waitOutside ? Reason::outside : Reason::transient;
            return false;
        }
        const bool empty = trial.sequence == 0 && trial.auditionEpoch == 0 && trial.outputGateToken == 0;
        if (state.kind == Kind::versionBlind ? !trial.valid() || trial.outputGateToken == 0 : !empty)
        {
            end (id);
            return false;
        }
        state.phase = Phase::running;
        state.trial = trial;
        return true;
    }
    // Only Runtime's verified same trial / same gate may advance its reader epoch.
    bool refreshTrial (Id id, ReferenceSessionIdentity active) noexcept
    {
        if (id != state.id || state.phase != Phase::running || state.kind != Kind::versionBlind || !active.valid()
            || active.sequence != state.trial.sequence || active.outputGateToken != state.trial.outputGateToken
            || active.auditionEpoch < state.trial.auditionEpoch) return false;
        state.trial = active;
        return true;
    }
    bool matchesTrial (Id id, ReferenceSessionIdentity trial) const noexcept
    {
        return state.phase == Phase::running && state.kind == Kind::versionBlind && state.id == id
            && state.trial.sequence == trial.sequence && state.trial.auditionEpoch == trial.auditionEpoch
            && state.trial.outputGateToken == trial.outputGateToken;
    }
    // Asynchronous completion/retirement must not clear a newer request.
    bool retireTrial (Id id, ReferenceSessionIdentity trial) noexcept
    {
        return matchesTrial (id, trial) && end (id);
    }
    bool end (Id id) noexcept
    {
        if (id == 0 || id != state.id) return false;
        state = {};
        owner = {};
        return true;
    }
private:
    static bool validIdentity (Kind kind, const Identity& who) noexcept
    {
        return who.sourceSelection != 0 && (kind == Kind::audition || who.editor != 0);
    }
    Id reserve (Kind kind, int slot, Identity who, bool admitted) noexcept
    {
        if (!admitted || slot < 1 || slot > 3 || !validIdentity (kind, who)) return 0;
        if (state.id != 0)
            return state.kind == kind && state.slot == slot && who == owner ? state.id : 0;
        return publish (kind, slot, who);
    }
    Id publish (Kind kind, int slot, Identity who) noexcept
    {
        if (lastId == maxId) return 0;
        owner = who;
        state = { ++lastId, Phase::waiting, Reason::stopped, {}, kind, slot };
        return state.id;
    }
    View state;
    Identity owner;
    Id lastId = 0;
};
}
