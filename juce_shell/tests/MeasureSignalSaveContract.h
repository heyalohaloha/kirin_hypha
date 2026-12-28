#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/measure/SignalPartialStatus.h"
#include "MeasureSignalFigureContract.h"
// After MeasurePanelCheck.h, which brings the SIGNAL label headers in their order.
#include <cmath>
#include <memory>

// Save for every SIGNAL reading with a value, also while the plan is shown
// beside its series. KIRIN_HYPHA_SIGSAVE_OUT=<dir> writes both faces.
namespace hypha::tests
{
inline bool signalSaveStaysOnPlanAndResult()
{
    using namespace measure_face;
    struct Shape { const char* family; Metric metric; const char* unit; const char* reference; const char* band; double first, step; };
    const Shape shapes[] {
        { "SWEEP", Metric::responseDb, "dB", "POST - PRE", "SWEEP", -0.9, 0.02 },
        { "HARMONIC SWEEP", Metric::harmonicDbc, "dBc", "H3", "SWEEP", -58., 0.1 },
        { "HARMONICS", Metric::harmonicDbc, "dBc", "POST / FUNDAMENTAL", "HARMONICS", -90., 1. },
        { "STEREO L", Metric::stereo, "dB", "L>L", "L/R", -0.9, 0.01 },
        { "SMPTE", Metric::imdDbc, "dBc", "POST", "SMPTE", -80., 2. },
        { "FOLD", Metric::aliasDbc, "dBc", "POST", "FOLD", -66., 1. },
        { "LOUDNESS", Metric::loudness, "LUFS", "INTEGRATED", "LOUDNESS", -21., 0.1 },
        { "STATIC", Metric::staticDb, "dBFS", "POST", "STATIC", -30., 1. },
    };
    const auto out = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_SIGSAVE_OUT", {});
    if (out.isNotEmpty() && ! juce::File (out).createDirectory().wasOk()) return false;
    const std::unique_ptr<observatory::View> heap (new observatory::View (observatory::Role::post));
    auto& view = *heap;
    view.setVisible (true);
    view.setDomain (observatory::Domain::measure);
    view.restoreMeasureMode (2);
    AutoSnapshot run;
    run.run = 1;
    run.revision = 1;
    view.setAutoSnapshot (run); // a SIGNAL point belongs to the run on screen
    std::uint64_t offered {}, token = 500;
    view.onMeasureSaveFile = [&] (auto value) { offered = value; };
    const char* at = "";
    const auto fail = [&] (const char* what) { std::cerr << "SIGNAL save: " << what << " (" << at << ")\n"; return false; };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto& shape : shapes)
        {
            at = shape.family;
            SignalSnapshot s;
            s.selection.origin = { 1, 7 };
            s.selection.plan = 8;
            s.selection.sampleRate = 48000;
            s.selection.buffer = 512;
            s.selection.repeats = 3;
            s.selection.family = shape.family;
            s.selection.segments = { { Wave::sine, 1000., 1000., -18., 48000, 1, "L/R" } };
            s.plans = { s.selection };
            ResultSeries series;
            series.origin = s.selection.origin;
            series.plan = s.selection.plan;
            series.revision = 1;
            series.trial = 1;
            series.qualified = true;
            series.metric = shape.metric;
            series.unit = shape.unit;
            series.reference = shape.reference;
            series.band = shape.band;
            for (int i = 0; i < 16; ++i)
            {
                SampleBin bin;
                bin.x = 100. * std::pow (1.35, i);
                bin.pre = shape.first;
                bin.post = shape.first + shape.step * i;
                bin.delta = shape.step * i;
                bin.coherent = true;
                series.bins.push_back (bin);
            }
            s.results = { series };
            s.standaloneReceipt = 77;
            for (const bool plan : { true, false })
            {
                s.viewingPlan = plan;
                view.setSignalSnapshot (s);
                for (const int width : { 300, 600, 900 })
                {
                    view.setSize (width, width * 2 / 3);
                    view.setMeasureFilePresentation (++token);
                    view.resized();
                    auto* save = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-save-result"));
                    const bool overflow = view.measureFileOverflowToken() == token;
                    if (! save || ! view.acceptsMeasureFilePresentation (token) || save->isVisible() == overflow) return fail ("not offered");
                    if (width == 900 && ! save->isVisible()) return fail ("no button at 900");
                    if (! save->isVisible()) continue;
                    if (view.getComponentAt (save->getBounds().getCentre()) != save) return fail ("covered");
                    for (auto* other : view.getChildren())
                        if (other != save && other->isVisible() && other->getComponentID().startsWith ("measure-")
                            && save->getBounds().intersects (other->getBounds()))
                        {
                            std::cerr << "save overlaps " << other->getComponentID() << " at " << width << ' ' << shape.family << '\n';
                            return false;
                        }
                    save->onClick();
                    if (offered != token) return fail ("click");
                    if (out.isNotEmpty() && width == 900 && (shape.metric == Metric::responseDb || shape.metric == Metric::harmonicDbc))
                    {
                        const auto name = juce::String (language == i18n::Language::japanese ? "ja" : "en")
                            + (plan ? "-plan-" : "-result-") + juce::String (shape.family).replaceCharacter (' ', '-') + ".png";
                        juce::FileOutputStream stream (juce::File (out).getChildFile (name));
                        if (! stream.openedOk() || ! stream.setPosition (0) || ! stream.truncate().wasOk()
                            || ! juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), stream))
                            return false;
                    }
                }
            }
            // No value (no receipt): no Save beside the plan.
            s.viewingPlan = true;
            s.standaloneReceipt = 0;
            view.setSignalSnapshot (s);
            view.setMeasureFilePresentation (++token);
            if (view.acceptsMeasureFilePresentation (token)) return fail ("offered without a value");
            // A changed plan, or the next take, retires the mark.
            s.standaloneReceipt = 77;
            view.setSignalSnapshot (s);
            view.setMeasureFilePresentation (++token);
            if (! view.acceptsMeasureFilePresentation (token)) return fail ("mark not restored");
            s.startTake (0, false);
            view.setSignalSnapshot (s);
            if (view.acceptsMeasureFilePresentation (token) || s.standaloneReceipt != 0) return fail ("kept after a new plan");
        }
    }
    at = "Japanese words";
    {
        const hypha::i18n::ScopedLanguage japanese (hypha::i18n::Language::japanese);
        const auto status = measure_face::partialStatusText ("PARTIAL 3  HW UNCALIBRATED  IMD+ALIAS BELOW PRE OR VARYING");
        for (const auto* english : { "PARTIAL", "UNCALIBRATED", "BELOW", "VARYING" })
            if (status.isEmpty() || status.contains (english)) return false;
        for (const auto* key : { "NONLINEAR", "NOISE FLOOR", "STATIC", "HARMONIC SWEEP", "RESULT", "PARTIAL" })
            if (hypha::i18n::tr (key) == juce::String (key)) return false;
    }
    at = "map";
    if (! signalMapHasNoGridLines (view, out)) return false;
    // A distortion at the test tone's own floor is a bound, never a value.
    signal_product::NativeResult floor {};
    floor.kind = 27;
    floor.qualifier = 3;
    floor.levels[0][0] = -152.66; // nearest rounding would print the lower -152.7
    floor.levels[0][2] = 20000.;
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const bool japanese = language == i18n::Language::japanese;
        const auto bound = japanese ? juce::String::fromUTF8 (u8"-152.6 dB 以下（測定限界）")
                                    : juce::String::fromUTF8 (u8"≤ -152.6 dB (limit)");
        at = "floor";
        if (! signal_product::toneLabel (floor).contains (bound)
            || ! signal_product::distortionLabel (floor).contains (bound)) return fail ("floor shown as a value");
        if (out.isEmpty()) continue;
        SignalSnapshot s;
        s.selection.origin = { 1, 7 };
        s.selection.plan = 8;
        s.selection.sampleRate = 48000;
        s.selection.buffer = 512;
        s.selection.repeats = 3;
        s.selection.locked = true;
        s.selection.family = "LEVEL x FREQ";
        s.selection.segments = { { Wave::sine, 1000., 1000., -18., 48000, 1, "L/R" } };
        s.plans = { s.selection };
        s.status = "0.00 dB / " + signal_product::distortionLabel (floor);
        s.standaloneReceipt = 77;
        s.viewingPlan = true;
        view.setSignalSnapshot (s);
        view.setSize (900, 600);
        view.setMeasureFilePresentation (++token);
        view.resized();
        juce::FileOutputStream stream (juce::File (out).getChildFile (juce::String (japanese ? "ja" : "en") + "-floor.png"));
        if (! stream.openedOk() || ! stream.setPosition (0) || ! stream.truncate().wasOk()
            || ! juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), stream))
            return false;
        // The assembled "PARTIAL ..." words, as the SIGNAL header shows them.
        s.status = "PARTIAL 3  HW UNCALIBRATED  IMD+ALIAS BELOW PRE OR VARYING";
        view.setSignalSnapshot (s);
        juce::FileOutputStream words (juce::File (out).getChildFile (juce::String (japanese ? "ja" : "en") + "-partial.png"));
        if (! words.openedOk() || ! words.setPosition (0) || ! words.truncate().wasOk()
            || ! juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), words))
            return false;
    }
    floor.levels[0][0] = 0.;
    // H739: with no bound the line says so in words; "(limit)" marks a number that was measured.
    if (signal_product::toneLabel (floor).contains ("(limit)")) return fail ("bound invented");
    return true;
}
}
#include "MeasureResultsSheetContract.h"
