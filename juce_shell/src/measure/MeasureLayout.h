#pragma once
#include "../HyphaLanguage.h"
#include "../signal/ProductSignalTypes.h"
#include "../HyphaPresentationContext.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::measure_face
{
using Box = juce::Rectangle<int>;
using Dot = juce::Point<float>;
struct MeasureLayout
{
    Box header, main, rail, controls, chart;
    explicit MeasureLayout (Box panel)
    {
        auto inside = panel.reduced (6);
        header = inside.removeFromTop (24);
        controls = inside.removeFromBottom (30);
        rail = inside.removeFromRight (juce::jlimit (112, 162, inside.getWidth() * 17 / 100));
        main = inside.withTrimmedRight (6);
        chart = main.reduced (42, 23);
    }
    bool horizontalTabs() const { return main.getWidth() >= 680; }
    Box familyStrip() const
    {
        return horizontalTabs() ? main.withHeight (28) : main.withWidth (juce::jmin (112, main.getWidth() / 4));
    }
    Box planPlot() const
    {
        return horizontalTabs() ? main.withTrimmedTop (familyStrip().getHeight())
                                : main.withTrimmedLeft (familyStrip().getWidth());
    }
    Box familyRow (int i) const
    {
        const auto strip = familyStrip();
        if (horizontalTabs())
        {
            // Proportion to the technical labels. Keep TIME short, reserve space for LEVEL × FREQ.
            constexpr int edges[] { 0, 124, 199, 329, 480, 619, 720, 859, 1000 };
            const auto x = [&] (int n) { return strip.getX() + strip.getWidth() * edges[n] / 1000; };
            return strip.withX (x (i)).withWidth (x (i + 1) - x (i));
        }
        return strip.withY (strip.getY() + strip.getHeight() * i / 8)
                    .withHeight (strip.getHeight() / 8);
    }
    static juce::String blockText (const juce::String& code)
    {
        if (code == "BLOCKED HOST") return "Check the DAW connection";
        if (code == "BLOCKED BUFFER") return "Check the DAW buffer size";
        if (code == "BLOCKED IDENTITY") return "Check the PRE and POST versions";
        if (code == "BLOCKED PAIR") return "Select a PRE to pair with POST";
        if (code == "BLOCKED PLAN") return "Select the measurement plan again";
        if (code == "BLOCKED OUTPUT") return "End the current audition first";
        if (code == "BLOCKED ADMISSION") return "This DAW setup is not yet verified";
        if (code == "BLOCKED POST") return "Open MEASURE in POST";
        if (code == "BLOCKED MODE") return "Select AUTO or SIGNAL";
        if (code == "BLOCKED CLOCK") return "Check the DAW audio engine";
        if (code == "BLOCKED PLAYING") return "Stop DAW playback first";
        if (code == "BLOCKED CONTROL") return "Check the test signal path";
        if (code == "BLOCKED PENDING") return "Wait for the current measurement";
        return "Check the test signal path";
    }
    static const char* familyAt (int i)
    {
        static const char* names[] = { "RESPONSE", "TIME", "DYNAMICS", "LEVEL x FREQ",
                                      "HARMONICS", "STEREO", "LOUDNESS", "HARDWARE" };
        return names[i];
    }
    static juce::String displayFamily (juce::String name)
    {
        return name.replace ("LEVEL x FREQ", juce::String::fromUTF8 (u8"LEVEL × FREQ"));
    }
    MeasureLayout inventory (std::size_t rows) const
    {
        auto result = *this;
        if (rows <= std::size_t (pageSize())) result.rail = rail.withBottom (controls.getBottom());
        result.main = main.withBottom (controls.getBottom());
        result.chart = result.main.reduced (42, 21);
        return result;
    }
    static const char* inventoryTitle (int i)
    {
        static const char* names[] = { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" };
        return names[i];
    }
    int pageSize() const noexcept { return juce::jlimit (1, 6, rail.getHeight() / 56); }
    Box row (int index, int count) const noexcept
    {
        if (count <= 0 || index < 0 || index >= count) return {};
        return rail.withY (rail.getY() + (rail.getHeight() * index) / count)
                   .withHeight (rail.getHeight() / count).reduced (1, 2);
    }
    static Box content (Box body) { return body.reduced (8).withTrimmedTop (32); }
};

struct MeasurePresentation
{
    AutoSnapshot automatic;
    SignalSnapshot signal;
    int page {};
    juce::String pathState, disabledReason;
    bool active() const noexcept
    {
        const auto stage = automatic.stage;
        return stage == SessionStage::measuring || stage == SessionStage::refining
            || stage == SessionStage::history || stage == SessionStage::preparing;
    }
    std::optional<PointId> hitTestResult (Dot, const MeasureLayout&) const;
    bool selectResult (PointId id)
    {
        if (const auto* point = automatic.lookup (id))
        {
            signal.selection = point->selection;
            signal.selection.locked = true;
            signal.viewingPlan = true;
            return true;
        }
        return false;
    }
};

namespace plot { juce::String stageLabel (SessionStage); }
void paintAuto (juce::Graphics&, const presentation::Context&, const MeasurePresentation&, const MeasureLayout&);
bool paintSeries (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&);
void paintSignal (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&, const juce::String&);
}
