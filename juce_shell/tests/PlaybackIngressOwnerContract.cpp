#include "../src/HyphaPlaybackIngressOwner.h"
#include <array>
#include <cassert>

struct KirinPlaybackIngress {};
static KirinPlaybackIngress fake;
static int prepared = 0, released = 0, observed = 0;
static uint8_t admissionSeen = 255;
static KirinPlaybackObservation clockSeen {};
static std::array<float, 4> pcmSeen {};
static bool allowPrepare = true;

extern "C" bool kirin_playback_ingress_prepare_slot (
    KirinPlaybackIngress** slot, uint64_t, uint64_t, uint32_t channels, uint32_t maxFrames)
{
    ++prepared;
    assert (slot && !*slot && channels == 2 && maxFrames == 2);
    if (!allowPrepare) return false;
    *slot = &fake;
    return true;
}

extern "C" bool kirin_playback_ingress_release_slot (
    KirinPlaybackIngress** slot, KirinPlaybackIngressSummary*)
{
    assert (slot && *slot == &fake);
    ++released;
    *slot = nullptr;
    return true;
}

extern "C" bool kirin_playback_ingress_observe (
    KirinPlaybackIngress* owner, KirinPlaybackObservation clock, uint8_t admission,
    const float* pcm, size_t samples)
{
    assert (owner == &fake);
    ++observed;
    clockSeen = clock;
    admissionSeen = admission;
    if (admission == 2)
    {
        assert (samples == 4 && pcm);
        std::copy_n (pcm, 4, pcmSeen.begin());
    }
    else
        assert (!pcm && samples == 0);
    return admission != 1;
}

int main()
{
    using Owner = hypha::PlaybackIngressOwner;
    using T = Owner::Transport;
    Owner owner;
    const float l[] {0.1f, 0.3f}, r[] {0.2f, 0.4f};
    const float* const input[] {l, r};
    const auto push = [&](T transport, bool exact, bool offline, bool excluded, int n = 2) {
        owner.observe (input, 2, n, transport, exact, 120, offline, excluded);
    };
    owner.release();
    push (T::playing, true, false, false);
    assert (observed == 0);
    allowPrepare = false;
    owner.prepare (48000, 2, 2);
    push (T::playing, true, false, false);
    assert (observed == 0);
    allowPrepare = true;
    owner.prepare (48000, 2, 2);
    push (T::playing, true, false, false);
    assert ((pcmSeen == std::array<float, 4>{0.1f, 0.2f, 0.3f, 0.4f}));
    assert (admissionSeen == 2 && clockSeen.project_frame == 120 && clockSeen.position_valid == 1);
    push (T::playing, true, false, true);
    assert (admissionSeen == 1);
    push (T::playing, false, false, false);
    assert (admissionSeen == 1 && clockSeen.position_valid == 0);
    push (T::playing, true, false, false, 3);
    assert (admissionSeen == 1);
    push (T::playing, true, true, false);
    assert (admissionSeen == 0 && clockSeen.offline == 1);
    push (T::unknown, false, false, false);
    assert (admissionSeen == 0 && clockSeen.transport == 0);
    push (T::stopped, false, false, false);
    assert (admissionSeen == 0 && clockSeen.transport == 1 && observed == 7);
    owner.prepare (48000, 2, 2);
    assert (prepared == 3 && released == 1);
    owner.release();
    owner.release();
    assert (released == 2);
}
