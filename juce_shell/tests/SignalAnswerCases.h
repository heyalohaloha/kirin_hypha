#pragma once
// SIGNAL as REAPER 7.71 on macOS answered it with the transport stopped
// (2026-12-24): nothing inserted, an EQ bell at 1 kHz, a 4:1 compressor.
#include "../src/measure/SignalAnswer.h"
#include "../src/signal/ProductFloorText.h"
#include "../src/HyphaDisplayDecimal.h"
namespace hypha::tests::signal_answer_cases
{
using namespace measure_face;
// A saved-file offer belongs to the mode it was first shown in, so each mode has its own.
inline std::uint64_t& pictureToken() { static std::uint64_t token = 71; return token; }
inline SignalSnapshot answered (double level, const char* gain, const juce::String& distortion)
{
    SignalSnapshot s;
    auto& plan = s.selection;
    plan.host = "REAPER"; plan.format = "VST3"; plan.plan = 1; plan.sampleRate = 48000; plan.buffer = 512;
    plan.repeats = 3; plan.locked = false; plan.family = "LEVEL x FREQ"; plan.measuredChannels = 2;
    plan.segments = {{ Wave::sine, 1000., 0., level, 48000, 1, "L/R" }};
    s.standaloneReceipt = 77;
    s.status = juce::String (gain) + " dB / THD " + distortion + " / 20.00 kHz";
    return s;
}
inline SignalSnapshot heard (Wave wave, double sent, double back)
{
    SignalSnapshot s = answered (-18., "0.00", {});
    s.selection.family = "LEVEL"; s.selection.plan = 2; s.selection.repeats = 1;
    s.selection.segments.front().wave = wave;
    if (wave == Wave::pink) s.selection.segments.front().hz = 0.;
    s.loudness = std::array<double, 2> { sent, back };
    s.status = display_number::fixedAscii (back - sent, 2) + " LU";
    return s;
}
inline juce::String belowFloor() { return signal_product::floorText (-132.4531981); }
inline void verify()
{
    using ::require;
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-9; };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        const auto bell = signal_answer::read (answered (-18., "5.95", belowFloor()));
        KIRIN_REQUIRE (bell && near (bell->change, 5.95) && near (bell->returned(), -12.05) && near (bell->hz, 1000.) && near (bell->top, 20.));
        KIRIN_REQUIRE (bell->distortion.contains ("132.4 dB"));
        const auto pressed = signal_answer::read (answered (-6., "-8.93", "-80.22 dB"));
        KIRIN_REQUIRE (pressed && near (pressed->change, -8.93) && near (pressed->returned(), -14.93) && pressed->distortion == "-80.22 dB");
    }
    // LEVEL answers with the loudness of what was sent and what came back.
    const auto loud = signal_answer::read (heard (Wave::pink, -24.31, -18.11));
    KIRIN_REQUIRE (loud && loud->loudness && loud->pink && near (loud->change, 6.2) && near (loud->returned(), -18.11)
                   && juce::String (loud->unit()) == " LU" && juce::String (loud->scale()) == "LUFS");
    auto l = heard (Wave::sine, -18.0, -18.0); KIRIN_REQUIRE (signal_answer::read (l).has_value());
    l.loudness.reset(); KIRIN_REQUIRE (! signal_answer::read (l));
    l = heard (Wave::sine, -18.0, -12.0); l.loudness = std::array<double, 2> { -18.0, -13.0 }; KIRIN_REQUIRE (! signal_answer::read (l));
    l = heard (Wave::sine, -18.0, -12.0); l.standaloneReceipt = 0; KIRIN_REQUIRE (! signal_answer::read (l));
    // On a stereo track the tone is read on the left; LUFS-M hears both sides, and a mono track has one.
    KIRIN_REQUIRE (! loud->left);
    auto side = answered (-18., "5.95", belowFloor());
    KIRIN_REQUIRE (signal_answer::read (side)->left);
    side.selection.measuredChannels = 1; KIRIN_REQUIRE (! signal_answer::read (side)->left);
    // Only the current receipt of an unchanged sine plan is an answer.
    const auto whole = answered (-18., "0.00", belowFloor());
    KIRIN_REQUIRE (signal_answer::read (whole).has_value());
    auto s = whole; s.standaloneReceipt = 0; KIRIN_REQUIRE (! signal_answer::read (s));
    s = whole; s.takeRequested = true; KIRIN_REQUIRE (! signal_answer::read (s));
    s = whole; s.takeInterrupted = true; KIRIN_REQUIRE (! signal_answer::read (s));
    s = whole; s.selection.edited = true; KIRIN_REQUIRE (! signal_answer::read (s));
    s = whole; s.selection.family = "HARMONICS"; KIRIN_REQUIRE (! signal_answer::read (s));
    s = whole; s.selection.segments.front().wave = Wave::pink; KIRIN_REQUIRE (! signal_answer::read (s));
    for (const char* other : { "COMPLETE", "CHANGED 0.10 / 5.95 dB / THD -80.22 dB / 20.00 kHz", "1.00 ... 2.00 dB / THD -80.22 dB / 20.00 kHz", "5.95 dB / THD -80.22 dB" })
    { s = whole; s.status = other; KIRIN_REQUIRE (! signal_answer::read (s)); }
}
template<class Save>
void render (observatory::View& view, Save&& save)
{
    pictureToken() = 72;
    view.restoreMeasureMode (2);
    view.setSignalSnapshot (answered (-18., "0.00", belowFloor())); save ("21-signal-same");
    view.setSignalSnapshot (answered (-18., "5.95", belowFloor())); save ("21-signal-bell");
    view.setSignalSnapshot (answered (-6., "-8.93", "-80.22 dB")); save ("21-signal-compressor");
    view.setSignalSnapshot (heard (Wave::sine, -18.0, -18.0)); save ("21-loudness-same");
    view.setSignalSnapshot (heard (Wave::pink, -24.31, -18.11)); save ("21-loudness-louder");
    auto plan = answered (-18., "0.00", belowFloor()); plan.standaloneReceipt = 0; plan.status = {};
    view.setSignalSnapshot (plan); save ("21-signal-plan");
    view.setSignalSnapshot ({});
    pictureToken() = 71;
    view.restoreMeasureMode (0);
    // AUTO before the list starts, and before its first reading.
    AutoSnapshot before; before.run = 0; before.revision = 90; before.stage = SessionStage::idle;
    view.setAutoSnapshot (before); save ("22-quick-before");
    AutoSnapshot first; first.run = first.autoObservedRun = 42; first.revision = 91; first.stage = SessionStage::measuring; first.decided = 34;
    view.setAutoSnapshot (first); save ("22-quick-first");
}
}
