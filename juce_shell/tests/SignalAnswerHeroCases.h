#pragma once
// Pictures of the SIGNAL results at 900x600 and 300x200, three materials per kind.
#include "../src/measure/MeasureLayout.h"
#include "../src/signal/ProductFloorText.h"
#include "SignalHeroFixtureData.h"
namespace hypha::tests::signal_hero_cases
{
using namespace measure_face;
namespace data = signal_hero_data;
enum class Kind { sweep, pink, envelope, step, harmonics, impulse };
enum class Material { real, same, missing };
inline SampleBin bin (double x, std::optional<double> pre, std::optional<double> post)
{
    SampleBin b;
    b.x = x;
    if (pre && std::isfinite (*pre)) b.pre = pre;
    if (post && std::isfinite (*post)) b.post = post;
    b.coherent = b.post.has_value();
    if (b.pre && b.post) b.delta = *b.post - *b.pre;
    if (! b.coherent) b.missingReason = "NO QUALIFIED RESPONSE";
    return b;
}
inline SignalSnapshot snapshot (Kind kind, Material material, const std::array<double, 31>& hz, const std::array<double, 31>& bell)
{
    SignalSnapshot snap;
    auto& p = snap.selection;
    p.origin = { 41, 3 }; p.plan = 2; p.sampleRate = 48000; p.buffer = 512; p.repeats = 3;
    p.host = "REAPER"; p.format = "VST3"; p.measuredChannels = 2;
    ResultSeries s;
    s.origin = p.origin; s.plan = p.plan;
    s.trial = s.revision = 71 + std::uint64_t (kind) * 3 + std::uint64_t (material); // the view reads equal numbers as one result
    s.qualified = true; s.band = "L";
    Wave wave = Wave::sweep;
    double from = 20., to = 20000.;
    std::uint64_t frames = 131072;
    const bool same = material == Material::same, missing = material == Material::missing;
    if (kind == Kind::sweep || kind == Kind::pink)
    {
        const bool pink = kind == Kind::pink;
        p.recipeCode = pink ? 13 : 23; p.family = pink ? "NOISE" : "RESPONSE";
        s.metric = Metric::responseDb; s.unit = "dB"; s.reference = pink ? juce::String ("H1") : juce::String::fromUTF8 (u8"ALIGNED τ");
        if (pink) { wave = Wave::pink; from = to = 0.; frames = 4 * 48000; }
        for (std::size_t i = 0; i < 31; ++i)
        {
            const bool lost = missing && (i == 12 || i == 17 || i >= 27);
            auto b = bin (pink ? data::pinkHz[i] : hz[i], {}, lost ? data::NAN_ : same ? 0. : pink ? data::pinkBell[i] : bell[i]);
            if (lost) b.missingReason = pink ? "LOW COHERENCE" : "NO QUALIFIED RESPONSE";
            s.bins.push_back (b);
        }
    }
    else if (kind == Kind::envelope)
    {
        p.recipeCode = 21; p.family = "ATTACK RELEASE"; s.metric = Metric::envelopeDb; s.unit = "dBFS"; s.reference = "RMS";
        wave = Wave::step; from = to = 1000.; frames = 6 * 48000;
        if (! same) s.band = missing ? "L" : "L MED3 63/10-90% A0.6/3.7 R542/584ms";
        for (std::size_t i = 0; i < 32; ++i)
        {
            const bool lost = missing && (i >= 8 && i < 12);
            auto b = bin (data::envelopeMs[i], data::envelopeSent[i], same ? data::envelopeSent[i] : data::envelopeBack[i]);
            if (lost) { b = bin (data::envelopeMs[i], {}, {}); b.missingReason = "NO PAIRED RMS"; }
            s.bins.push_back (b);
        }
    }
    else if (kind == Kind::step)
    {
        p.recipeCode = 19; p.family = "STEP"; s.metric = Metric::impulse; s.unit = "FS"; s.reference = "STEP";
        wave = Wave::step; from = to = 1000.; frames = 48000;
        s.band = missing ? juce::String::fromUTF8 (u8"L  MED3  OVER 65.342%  SETTLE —")
               : same ? juce::String ("L  MED3  OVER 0.000%  SETTLE <0.001ms") : juce::String ("L  MED3  OVER 65.342%  SETTLE 3.479ms");
        for (std::size_t i = 0; i < 32; ++i)
        {
            const bool lost = missing && (i >= 9 && i < 13);
            s.bins.push_back (bin (data::stepMs[i], data::stepSent[i], lost ? data::NAN_ : same ? data::stepSent[i] : data::stepBack[i]));
        }
    }
    else if (kind == Kind::harmonics)
    {
        p.recipeCode = 27; p.family = "HARMONICS"; s.metric = Metric::harmonicDbc; s.unit = "dBc";
        s.reference = "POST / FUNDAMENTAL"; s.band = "HARMONICS"; wave = Wave::sine; from = to = 1000.; frames = 48000;
        const double measured[] { -96., -80.2, -108., -101., -112., -106., -118., -115., -121., -119., -124., -122., -125., -123., -126., -124., -126., -125., -127., -126., -127., -126., -128. };
        for (int order = 2; order <= 24; ++order)
        {
            const bool lost = same || (missing && (order == 3 || order > 14));
            s.bins.push_back (bin (order * 1000., {}, lost ? data::NAN_ : measured[order - 2]));
        }
        const auto tail = juce::String (" 20 Hz - 20.0 kHz");
        snap.status = same ? "THD " + signal_product::floorText (-132.4531981) + tail : "THD -80.22 dB" + tail;
    }
    else
    {
        p.recipeCode = 23; p.family = "RESPONSE"; s.metric = Metric::impulse; s.unit = "FS"; s.reference = juce::String::fromUTF8 (u8"ALIGNED τ");
        s.band = missing ? juce::String::fromUTF8 (u8"L   PRE-RING —   TO −60 dB —")
               : same ? juce::String::fromUTF8 (u8"L   PRE-RING <0.01%   TO −60 dB <0.001 ms") : juce::String::fromUTF8 (u8"L   PRE-RING 0.50%   TO −60 dB 4.200 ms");
        for (std::size_t i = 0; i < 32; ++i)
        {
            const bool lost = missing && (i >= 18 && i < 22);
            const double v = same ? (i == 16 ? 1. : 0.) : data::impulseBell[i];
            s.bins.push_back (bin (data::impulseMs[i], {}, lost ? data::NAN_ : v));
        }
    }
    p.segments = {{ wave, from, to, -18., frames, 5, "L" }};
    snap.viewingPlan = false;
    snap.results.push_back (std::move (s));
    if (kind == Kind::sweep || kind == Kind::impulse)
    {
        // The sweep also answers phase: the page button belongs to the picture.
        auto other = snap.results.front();
        other.metric = Metric::phaseRad; other.unit = "rad";
        // The worker's order: a sweep's phase comes first. An impulse is shown on its own page.
        snap.results.insert (kind == Kind::sweep ? snap.results.begin() : snap.results.end(), std::move (other));
    }
    return snap;
}
inline void render (observatory::View& view, const juce::File& folder, const juce::String& language,
                    const std::array<double, 31>& hz, const std::array<double, 31>& bell)
{
    using ::require;
    // A result belongs to the run on screen; the view drops any other.
    AutoSnapshot owner; owner.run = owner.autoObservedRun = 41; owner.revision = 900; owner.stage = SessionStage::idle;
    view.restoreMeasureMode (2); // a change of mode drops the frame: give the run after it
    view.setAutoSnapshot (owner);
    static constexpr const char* kinds[] { "sweep", "pink", "envelope", "step", "harmonics", "impulse" };
    static constexpr const char* materials[] { "real", "same", "missing" };
    for (int k = 0; k < 6; ++k)
        for (int m = 0; m < 3; ++m)
        {
            const auto snap = snapshot (Kind (k), Material (m), hz, bell);
            KIRIN_REQUIRE (snap.results[snap.resultIndex()].matches (snap.selection) && snap.results[snap.resultIndex()].supportsPlot());
            view.setSignalSnapshot (snap);
            KIRIN_REQUIRE (view.selectedSignal().origin == snap.selection.origin); // the picture is of this result
            for (const int width : { 900, 300 })
            {
                view.setMeasureFilePresentation (71);
                view.setSignalControls (71, true);
                view.setSize (width - 1, width * 2 / 3); view.setSize (width, width * 2 / 3);
                const auto pixels = view.createComponentSnapshot (view.getLocalBounds(), true, 2.f);
                const auto name = juce::String ("24-signal-") + kinds[k] + "-" + materials[m] + "-" + language
                                + (width == 900 ? "" : "-300") + ".png";
                juce::FileOutputStream stream (folder.getChildFile (name));
                KIRIN_REQUIRE (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (pixels, stream));
            }
        }
    view.setMeasureFilePresentation (0);
    view.setSize (900, 600);
    view.setSignalSnapshot ({});
}
}
