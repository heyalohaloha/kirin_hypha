#include "../../src/live_compare/LiveCompareClock.h"
#include "../../src/live_compare/ReaperWatchFlush.h"
#include <cstdio>
#include <cstdlib>
using namespace hypha::live_compare;
static void require (bool ok, const char* why)
{ if (! ok) { std::fprintf (stderr, "%s\n", why); std::exit (1); } }
int main()
{
    const hypha::HostAuxiliaryClock missing { 0, hypha::AuxiliaryClockSource::vst3Continuous, false };
    GapDetector gaps;
    require (! gaps.observe (1000000000, 512, 48000), "initial callback");
    require (! gaps.observe (1020000000, 0, 48000), "one empty callback inside the deadline");
    require (gaps.observe (1030000000, 512, 48000), "a flush cannot hide a 30 ms PCM gap");
    require (! gaps.observe (1040000000, 512, 48000), "normal cadence resumes");
    for (int variant = 0; variant < 14; ++variant)
    {
        ReaperWatchFlush flush;
        hypha::HostProcessClock pcm {};
        pcm.auxiliary = missing;
        pcm.playing = pcm.hasPosition = pcm.inputPresentationValid = pcm.outputPresentationValid = true;
        pcm.positionSamples = -480;
        require (! flush.observe (pcm, 0, 2, true, 1, 1, 1, 1), "no audio boundary yet");
        require (! flush.observe (pcm, 512, 2, true, 2, 1, 1, 1), "PCM is always processed");
        auto next = pcm;
        next.positionSamples = 32;
        if (variant == 1) ++next.positionSamples;
        if (variant == 2) next.playing = false;
        if (variant == 3) next.hasPosition = false;
        if (variant == 4) ++next.outputPresentationSamples;
        if (variant == 5) next.inputPresentationValid = false;
        if (variant == 6) next.loop.active = true;
        if (variant == 7) next.auxiliary.source = hypha::AuxiliaryClockSource::unavailable;
        require (flush.observe (next, 0, variant == 8 ? 1 : 2, variant != 9,
                                variant == 10 ? 4 : 3, variant == 11 ? 2 : 1, variant == 12 ? 2 : 1,
                                variant == 13 ? 2 : 1)
                    == (variant == 0), "only an adjacent matching flush preserves Watch");
        pcm.positionSamples = 32;
        require (flush.observe (pcm, 0, 2, true, 4, 1, 1, 1) == (variant == 0),
                 "an empty callback cannot revive a broken range");
    }
    ContinuousClock ordinary, reaper;
    for (int n = 0; n < 20; ++n)
    {
        require (! ordinary.next (missing, 512).valid, "uncertified VST3 remains unavailable");
        const auto reading = reaper.next (missing, 512, true);
        require (reading.valid && reading.samples == n * 512, "certified REAPER counts actual processing");
        require (reading.basis == ClockBasis::reaperProcessing, "REAPER has distinct provenance");
    }
    require (! reaper.next (missing, 512).valid, "certificate loss fences origin");
    ContinuousClock absentSource;
    require (!absentSource.next ({}, 512, true).valid, "missing source cannot become generic plugin frames");
    ContinuousClock ordinaryMissing;
    for (int n = 0; n < 20; ++n)
        require (!ordinaryMissing.next ({}, 512).valid, "unclassified missing source never seeds K");
    const hypha::HostAuxiliaryClock realVst3 { 0, hypha::AuxiliaryClockSource::vst3Continuous, true };
    require (!ordinaryMissing.next (realVst3, 512).valid
             && ordinaryMissing.next (realVst3, 512).valid, "first real wrapper clock fences the missing origin");
    require (!ordinaryMissing.next ({}, 512).valid, "clock loss immediately withdraws correspondence");
    ContinuousClock other;
    const auto au = other.next ({ 999, hypha::AuxiliaryClockSource::audioUnitRender, true }, 512, true);
    require (au.basis == ClockBasis::audioUnitRender && au.samples == 999, "AU never becomes REAPER");
    std::puts ("REAPER counter: missing VST3, provenance, certificate loss, AU isolation PASS");
}
