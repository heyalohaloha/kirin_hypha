#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include <cmath>

// The SIGNAL map: observed neighbours paint as one surface (no grid lines), an
// unobserved bin stays blank. KIRIN_HYPHA_SIGSAVE_OUT=<dir> writes the pictures.
namespace hypha::tests
{
inline bool signalMapHasNoGridLines (observatory::View& view, const juce::String& out)
{
    using namespace measure_face;
    std::uint64_t revision = 100; // a new revision: the view repaints only new results
    const auto snapshot = [&] (int orders, int missing, bool flat) {
        ++revision;
        SignalSnapshot s;
        s.selection.origin = { 1, 7 };
        s.selection.plan = 8;
        s.selection.sampleRate = 48000;
        s.selection.buffer = 512;
        s.selection.repeats = 3;
        s.selection.family = "HARMONIC SWEEP";
        s.selection.segments = { { Wave::sweep, 20., 20000., -18., 48000, 1, "L/R" } };
        s.plans = { s.selection };
        for (int order = 0; order < orders; ++order)
        {
            ResultSeries series;
            series.origin = s.selection.origin;
            series.plan = s.selection.plan;
            series.revision = revision;
            series.trial = 1;
            series.qualified = true;
            series.metric = Metric::harmonicDbc;
            series.unit = "dBc";
            series.reference = "H" + juce::String (order + (orders == 1 ? 3 : 2));
            series.band = "SWEEP";
            for (int i = 0; i < 30; ++i)
            {
                SampleBin bin;
                bin.x = 20. * std::pow (2., i / 3.);
                bin.coherent = ! (i == missing && order == 1);
                if (bin.coherent)
                    bin.post = flat ? -60. : -92. + 30. * std::sin (i * 0.2 + order) - 6. * order;
                else bin.missingReason = "BELOW FLOOR";
                series.bins.push_back (bin);
            }
            s.results.push_back (series);
        }
        s.viewingPlan = false;
        s.standaloneReceipt = 77;
        view.setSignalSnapshot (s);
        view.setSize (900, 600);
        view.resized();
        return view.createComponentSnapshot (view.getLocalBounds());
    };
    // -60 dBc is exactly the middle colour of the map's scale.
    const auto holes = [&view] (const juce::Image& image) {
        const juce::Colour cell { 0xff69d9de };
        juce::Rectangle<int> field;
        int painted = 0;
        for (int y = 110; y < view.bodyBounds().getBottom() - 40; ++y) // the legend below the map has the same colour
            for (int x = 40; x < 700; ++x)
                if (image.getPixelAt (x, y) == cell)
                {
                    field = field.isEmpty() ? juce::Rectangle<int> (x, y, 1, 1) : field.getUnion ({ x, y, 1, 1 });
                    ++painted;
                }
        return painted < 40000 ? -1 : field.getWidth() * field.getHeight() - painted;
    };
    const auto first = snapshot (4, -1, true);
    const auto whole = holes (first);
    if (whole != 0)
    {
        std::cerr << "SIGNAL map: grid lines, " << whole << " pixels\n";
        if (out.isNotEmpty())
        {
            juce::FileOutputStream stream (juce::File (out).getChildFile ("map-failed.png"));
            if (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk())
                juce::PNGImageFormat().writeImageToStream (first, stream);
        }
        return false;
    }
    if (holes (snapshot (4, 12, true)) <= 0) { std::cerr << "SIGNAL map: a missing bin was filled\n"; return false; }
    if (out.isNotEmpty())
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage scoped (language);
            for (const int orders : { 4, 1 })
            {
                const auto image = snapshot (orders, 12, false);
                juce::FileOutputStream stream (juce::File (out).getChildFile (
                    juce::String (language == i18n::Language::japanese ? "ja" : "en") + "-map-" + juce::String (orders) + ".png"));
                if (! stream.openedOk() || ! stream.setPosition (0) || ! stream.truncate().wasOk()
                    || ! juce::PNGImageFormat().writeImageToStream (image, stream))
                    return false;
            }
        }
    return true;
}
}
