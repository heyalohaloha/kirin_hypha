#pragma once
#include "../../src/live_compare/LiveCompareAlign.h"

// Deterministic owner/audio interleavings. No scheduler or wall-clock assumptions.
inline void alignWatchRaces()
{
    using hypha::live_compare::AlignWatch;
    {
        AlignWatch w; w.watchKept (1000); w.record (w.snapshot().kept);
        require (w.takenOver() == 1000 && w.takenOver() == 0, "watch receipt consumed once");
    }
    {
        AlignWatch w; w.watchKept (1000); w.watchNext (2000);
        w.record (w.snapshot().next); w.watchNext (0);
        require (w.takenOver() == 0, "rejected next never drops kept");
    }
    {
        AlignWatch w; w.watchKept (1000); w.watchNext (2000);
        const auto delayed = w.snapshot().next; w.watchKept (2000);
        require (w.takenOver() == 0, "promotion alone is not a receipt");
        w.watchNext (3000); w.record (delayed); w.record (w.snapshot().next); w.watchNext (0);
        require (w.takenOver() == 2000, "promoted delayed receipt survives rejected later match");
    }
    for (bool delayed : { false, true }) for (int count : { 8193, 100000, 1000000 })
    {
        AlignWatch w; w.watchKept (1000); const auto seen = w.snapshot().kept;
        if (!delayed) w.record (seen);
        for (int i = 0; i < count; ++i) { w.watchNext (2000); w.watchNext (0); }
        if (delayed) w.record (seen);
        require (w.takenOver() == 1000, "kept identity survives unrelated publications without epoch wrap");
    }
    {
        AlignWatch w; w.watchKept (1000);
        for (int i = 0; i < 32767; ++i) { w.watchNext (2000); w.watchNext (0); }
        w.record (w.snapshot().kept);
        w.watchNext (2000); w.watchNext (0);
        require (w.takenOver() == 1000 && w.takenOver() == 0, "receipt spanning the old epoch wrap is consumed exactly once");
    }
    {
        using namespace hypha::live_compare;
        AlignReadiness readiness; readiness.observe (true, true, true, 0);
        readiness.watchKept (1000, 2); readiness.watchNext (2000, 2);
        static AlignReadiness* clock = nullptr; clock = &readiness;
        betweenAlignWatchStoresForTest = [] { clock->observe (true, true, true, 2000); };
        readiness.watchKept (2000, 2);
        betweenAlignWatchStoresForTest = nullptr; clock = nullptr;
        require (readiness.takenOver() == 2000 && readiness.takenOver() == 0,
                 "audio between promotion stores records the promoted identity once");
    }
    {
        AlignWatch w; w.identityNearLimitForTest(); w.watchNext (1000);
        const auto last = w.snapshot().next; w.watchKept (1000); w.record (last);
        require (w.takenOver() == 1000 && w.takenOver() == 0, "last legitimate identity is recovered once");
        w.watchNext (2000); require (w.snapshot().next == 0, "exhaustion never recycles a historic identity");
        w.watchKept (2000); w.record (last);
        require (w.takenOver() == 0, "exhausted watch refuses a stale final receipt");
    }
    for (bool legitimate : { false, true })
    {
        AlignWatch w; w.watchKept (1000); w.watchNext (2000);
        const auto rejected = w.snapshot().next; w.watchNext (0); w.watchNext (3000);
        const auto next = w.snapshot().next;
        if (legitimate) w.record (next);
        w.record (rejected); w.watchKept (3000);
        require (w.takenOver() == (legitimate ? 3000 : 0), "stale receipt neither creates nor destroys new identity's hit");
    }
    {
        static AlignWatch* interrupted = nullptr;
        AlignWatch w; w.watchKept (1000); w.watchNext (2000); interrupted = &w;
        hypha::live_compare::betweenAlignWatchLoadsForTest = [] { interrupted->watchKept (2000); };
        const auto seen = w.snapshot();
        hypha::live_compare::betweenAlignWatchLoadsForTest = nullptr; interrupted = nullptr;
        if (AlignWatch::frames (seen.next) == 2000) w.record (seen.next);
        if (AlignWatch::frames (seen.kept) == 2000) w.record (seen.kept);
        require (w.takenOver() == 2000 && w.takenOver() == 0, "promotion between loads keeps a single identifiable receipt");
    }
    {
        using namespace hypha::live_compare;
        static const AlignReadiness* interrupted = nullptr;
        static std::int64_t consumed = 0;
        AlignReadiness readiness;
        readiness.observe (true, true, true, 0);
        readiness.watchKept (1000, 2); readiness.watchNext (2000, 2); interrupted = &readiness;
        betweenAlignWatchLoadsForTest = [] { interrupted->watchKept (2000, 2); };
        afterAlignWatchKeptForTest = [] (const AlignReadiness& clock) { consumed = clock.takenOver(); };
        readiness.observe (true, true, true, 2000);
        betweenAlignWatchLoadsForTest = nullptr; afterAlignWatchKeptForTest = nullptr; interrupted = nullptr;
        require (consumed == 2000 && readiness.takenOver() == 0,
                 "one K step is not re-registered when owner consumes between identical snapshot words");
    }

}

static void scopedReleasePreservesPublicationAndIdentity()
{
    using namespace hypha::live_compare;
    const AlignScope x {{3, 5, 7, 9}, {true, 22, 91, 4}};
    const AlignScope y {{3, 5, 7, 9}, {true, 22, 92, 4}};
    const AlignScope restarted {{3, 6, 7, 9}, {true, 22, 91, 4}};
    {
        AlignWatch watch; watch.watchKept (1000, x, 4);
        const auto old = watch.snapshot().kept;
        watch.notify (old, y, AlignWatch::takeover);
        watch.release (y, 7);
        require (!watch.takeReleased (x) && watch.takenOver (x) == 0,
                 "NX8 unrelated scope cannot create or consume a receipt");
        watch.release (x, 4);
        require (!watch.takeReleased (x), "NX8 same-clock proof never retires a fresh correction");
        watch.release (x, 6);
        watch.moveKeptScope (x, restarted);
        require (watch.snapshot().kept == old && !watch.takeReleased (x) && watch.takeReleased (restarted),
                 "NX8 only the same ID crosses the scope transfer with its existing receipt");
        watch.watchNext (1000, restarted, 8); watch.watchKept (1000, restarted, 8);
        watch.notify (old, restarted, AlignWatch::releaseProof, 9);
        require (watch.snapshot().kept != old && !watch.takeReleased (restarted),
                 "NX8 equal value under fresh ownership never reuses a receipt identity");
    }
    {
        AlignWatch watch; watch.watchKept (1000, x, 4);
        static AlignWatch* active = nullptr; static AlignScope proofScope;
        active = &watch; proofScope = y;
        duringAlignScopePublicationForTest = [] {
            active->release (AlignScope {}, 7); // an unrelated callback cannot occupy the deferred receipt
            active->release (proofScope, 7);
            active->notify (active->snapshot().next, proofScope, AlignWatch::takeover);
            require (active->takeoverInFlight(), "NX8 a sealed-but-busy takeover is not yet owner-usable");
        };
        watch.watchNext (2000, y, 4);
        duringAlignScopePublicationForTest = nullptr; active = nullptr;
        watch.watchKept (2000, y, 4); watch.retryProofs();
        require (watch.takeReleased (y) && !watch.takeReleased (y),
                 "NX8 the already-reserved busy release is recovered, even across promotion");
        require (!watch.takeoverInFlight() && watch.takenOver (y) == 2000,
                 "NX8 settlement releases the owner fence with the exact takeover");
    }
    {
        AlignWatch watch; watch.watchKept (1000, x, 4); watch.release (x, 7);
        static AlignWatch* active = nullptr; static AlignScope proofScope;
        active = &watch; proofScope = y;
        duringAlignScopePublicationForTest = [] { active->release (proofScope, 7); };
        watch.watchNext (2000, y, 4);
        duringAlignScopePublicationForTest = nullptr; active = nullptr;
        watch.watchNext (0); watch.watchNext (2000, y, 8); watch.retryProofs();
        require (watch.takeReleased (x), "NX8 a rejected next leaves the independent kept receipt");
        watch.watchKept (2000, y, 8);
        require (!watch.takeReleased (y), "NX8 an arm after proof never picks up its predecessor");
    }
}
