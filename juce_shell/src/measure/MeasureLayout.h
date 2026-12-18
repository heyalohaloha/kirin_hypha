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
    // SIGNAL only: share this geometry between rendering and button hit tests.
    // AUTO and RESULT keep the full inventory rail.
    Box familyStrip() const { return main.withWidth (juce::jmin (96, main.getWidth() / 4)); }
    int planInset() const { return juce::jmax (0, rail.getWidth() - 116); }
    Box planPlot() const
    {
        return main.withRight (main.getRight() + planInset()).withTrimmedLeft (familyStrip().getWidth());
    }
    Box familyRow (int i) const
    {
        const auto strip = familyStrip();
        const int first = strip.getHeight() * i / 8;
        return strip.withY (strip.getY() + first).withHeight (strip.getHeight() * (i + 1) / 8 - first);
    }
    static juce::String blockText (const juce::String& code)
    {
        if (code == "BLOCKED HOST") return "The measurement path is not ready. Check the track's audio processing";
        if (code == "BLOCKED BUFFER") return "Cannot read the I/O buffer. Check the DAW audio device";
        if (code == "BLOCKED BUFFER SOURCE") return "Cannot read the DAW buffer size. Check the active audio device";
        if (code == "BLOCKED OS") return "AUTO and SIGNAL need macOS 14.2 or later";
        if (code == "BLOCKED IDENTITY") return "Cannot verify the measurement pair. Check that PRE and POST use the same version";
        if (code == "BLOCKED PAIR") return "In POST, select the PRE just before it on the same track";
        if (code == "BLOCKED PLAN") return "Select the measurement plan again";
        if (code == "BLOCKED OUTPUT") return "End the current audition first";
        if (code == "BLOCKED ADMISSION") return "Measurement is not ready. Use SOUND to check incoming audio";
        if (code == "BLOCKED POST") return "Open MEASURE in POST";
        if (code == "BLOCKED MODE") return "Select AUTO or SIGNAL";
        if (code == "BLOCKED CLOCK") return "Check the DAW audio engine";
        if (code == "BLOCKED AU NO CALLBACK") return "No stopped audio processing. Select the empty audio measurement track and keep the DAW stopped";
        if (code == "BLOCKED AU LOGIC BUFFER") return "Cannot verify the Logic output buffer. Check the audio output of the measurement project";
        if (code == "BLOCKED AU TRANSPORT") return "Cannot confirm stop. Stop playback and select the measurement track";
        if (code == "BLOCKED AU POSITION") return "No stopped position. Select the measurement track again";
        if (code == "BLOCKED AU RENDER CLOCK") return "No DAW render clock. Select the measurement track again";
        if (code == "BLOCKED AU FORMAT") return "Check the plug-in channel and sample format";
        if (code == "BLOCKED AU RECORDING OR BYPASS") return "Stop recording or bounce and turn off bypass";
        if (code == "BLOCKED AU CLOCK PENDING") return "Waiting for continuous audio processing. Keep the DAW stopped";
        if (code == "BLOCKED AU INITIALISING") return "Preparing AU measurement. Wait until Start is available";
        if (code == "BLOCKED PLAYING") return "Stop DAW playback first";
        if (code == "BLOCKED AU LOGIC PLAYING") return "Stop playback. On Stereo Out, use PRE then POST on an empty audio track instead";
        if (code == "BLOCKED AU HOST IDENTITY") return "Cannot identify the DAW. Check the AU instance in this project";
        if (code == "BLOCKED AU SEPARATE PROCESS")
            return "AUTO and SIGNAL are not yet available in this separate AU process";
        if (code == "BLOCKED LOGIC ROUTE") return "For this measurement, put PRE then POST on one empty audio track";
        if (code == "BLOCKED LOGIC PRE") return "Select the PRE on this track and end any other measurement";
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
        const auto key = "SIGNAL family: " + name;
        const auto localized = i18n::tr (key);
        if (localized != key) return localized;
        return name.replace ("LEVEL x FREQ", juce::String::fromUTF8 (u8"LEVEL × FREQ"));
    }
    MeasureLayout inventory (std::size_t rows) const
    {
        auto result = *this;
        // Freeze the page capacity before borrowing any empty header or control
        // space. The next-page button still uses the original capacity.
        result.inventoryPageSize = pageSize();
        if (rows <= std::size_t (pageSize())) result.rail = rail.withBottom (controls.getBottom());
        result.main = main.withBottom (controls.getBottom());
        result.chart = result.main.reduced (42, 21);
        if (result.chart.getWidth() < 150 || result.chart.getHeight() < 52)
        {
            result.compactInventory = true;
            // A 100% page has just 30 px above the pager. Borrow the right
            // of the header, not the pager: 54 - 4 - 6 = 44 px for three lines.
            result.rail = result.rail.withLeft (result.rail.getRight() - 128);
            result.main = result.main.withRight (result.rail.getX() - 6);
            if (result.rail.getHeight() < inventoryRowMinimum)
            {
                result.rail = result.rail.withTop (header.getY());
                result.header = header.withRight (result.main.getRight());
            }
            result.chart = result.main.reduced (6, 16);
        }
        return result;
    }
    // Shared by the AUTO painter and its hit test. SIGNAL keeps its own geometry.
    static constexpr int inventoryRowMinimum = 4 + 6 + 12 + 15 + 12;
    bool compactInventory {};
    int inventoryPageSize {};
    bool drawsInventory() const noexcept
    {
        return header.getHeight() >= 24 && header.getWidth() >= 128
            && main.getWidth() >= 128 && rail.getWidth() >= 112
            && rail.getHeight() / pageSize() >= inventoryRowMinimum;
    }
    bool drawsTerrain() const noexcept
    {
        return drawsInventory() && chart.getWidth() >= (compactInventory ? 116 : 150)
            && chart.getHeight() >= (compactInventory ? 28 : 52);
    }
    static const char* inventoryTitle (int i)
    {
        static const char* names[] = { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" };
        return names[i];
    }
    int pageSize() const noexcept
    {
        return inventoryPageSize ? inventoryPageSize : juce::jlimit (1, 6, rail.getHeight() / 56);
    }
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
    std::optional<Dot> terrainHover; // UI-only; never retained or sent with a plan.
    std::optional<PointId> terrainHoverPoint (const MeasureLayout&) const;
    void paintTerrainHover (juce::Graphics&, const MeasureLayout&) const;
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
