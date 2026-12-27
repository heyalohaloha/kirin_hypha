// Pure template test, registered in StoppedMeasurementScope.
#pragma once
#include "../src/HyphaPostReturnFade.h"
#include <array>
#include <cstdlib>
namespace hypha::signal_measure::test
{
struct FadeAudio
{
    std::array<std::array<double, 480>, 3> samples {};
    int getNumChannels() const { return 3; }
    int getNumSamples() const { return 480; }
    double getSample (int ch, int n) const { return samples[ch][n]; }
    double* getWritePointer (int ch) { return samples[ch].data(); }
    void clear() { for (auto& row : samples) row.fill (0.); }
    void fill() { for (auto& row : samples) row.fill (1.); }
};
inline void checkFade (bool ok) { if (!ok) std::abort(); }
inline void testH757ReturnFade()
{
    PostReturnFade f;
    FadeAudio a;
    f.muted(); a.fill(); checkFade (f.pass (a, 48000));
    checkFade (a.samples[0][0] == 0. && a.samples[0][479] < 0.5 && f.active());
    a.fill(); checkFade (f.pass (a, 48000)); checkFade (! f.active());
    checkFade (a.samples[0][0] > 0.499 && a.samples[2][479] < 1.);
    a.fill(); checkFade (f.pass (a, 48000)); checkFade (a.samples[2][0] == 1.);
    f.muted(); a.fill(); checkFade (f.pass (a, 48000));
    a.fill(); checkFade (f.pass (a, 96000)); checkFade (f.active());
    a.fill(); checkFade (f.pass (a, 96000)); checkFade (!f.active());
    // An unknown rate counts as 384 kHz: from zero to the end in 7680 samples, so
    // never in less than 20 ms, whatever the last known rate was.
    f.muted(); a.fill(); checkFade (f.pass (a, 0)); checkFade (a.samples[1][0] == 0. && f.active());
    for (int block = 1; block < 16; ++block) { checkFade (f.active()); a.fill(); checkFade (f.pass (a, 0)); }
    checkFade (! f.active()); a.fill(); checkFade (f.pass (a, 0)); checkFade (a.samples[1][479] == 1.);
    // A malformed callback must never spend the 20 ms with zero channels.
    struct EmptyAudio {
        int getNumChannels() const { return 0; }
        int getNumSamples() const { return 4096; }
        double getSample (int, int) const { return 0.; }
        double* getWritePointer (int) { return nullptr; }
    } empty;
    f.muted(); checkFade (f.pass (empty, 44100)); checkFade (f.active());
    a.fill(); checkFade (f.pass (a, 44100)); checkFade (a.samples[0][0] == 0.);
    // Muted again halfway: the next rise starts from zero, never from the old gain.
    f.muted(); a.fill(); checkFade (f.pass (a, 48000)); f.muted();
    a.fill(); checkFade (f.pass (a, 48000)); checkFade (a.samples[1][0] == 0.);
}
}
