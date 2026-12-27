#include <memory>
#include "SpaceFieldContractTest.h"
#include "SpaceLiveContract.h"
#include "SpaceDirectionContract.h"
#include "SpaceNoInputContract.h"
#include "../src/HyphaMonoSumPainter.h"
#include "../src/HyphaMonoSumHistory.h"
#include "../src/HyphaSpaceAppearance.h"
#include "../src/HyphaSpacePainter.h"
#include "../src/HyphaTheme.h"
#include <cmath>
#include <functional>
#include <limits>

#include "../src/HyphaMaterialCache.h"
#include "../src/HyphaObservatoryView.h"

#include <cstdlib>
#include <iostream>
#include <utility>

namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "SPACE field contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_SPACE_REQUIRE(expression) require ((expression), #expression, __LINE__)

KirinMeterSession fixture (bool sideDominant)
{
    KirinMeterSession meter {};
    meter.generation = 12;
    meter.active_frames = 48'000u * 18u;
    meter.observed_frames = meter.active_frames;
    meter.sample_rate = 48'000;
    meter.state = KIRIN_METER_SESSION_ACTIVE;
    meter.lufs_m = -17.0;
    meter.channels = 2;
    meter.balance_state = KIRIN_BALANCE_NUMERIC;
    meter.balance_db = sideDominant ? -1.4 : 0.6;
    meter.correlation = sideDominant ? -0.72 : 0.94;
    meter.field_size = KIRIN_STEREO_FIELD_SIZE;
    meter.field_observation_count = 30;
    constexpr size_t centre = KIRIN_STEREO_FIELD_SIZE / 2u;
    for (size_t offset = 2u; offset < KIRIN_STEREO_FIELD_SIZE - 2u; ++offset)
    {
        const size_t row = sideDominant ? centre : offset;
        const size_t column = sideDominant ? offset : centre;
        const int distance = std::abs ((int) offset - (int) centre);
        meter.field_density[row * KIRIN_STEREO_FIELD_SIZE + column]
            = static_cast<uint8_t> (juce::jmax (36, 255 - distance * 17));
    }
    // A plausible MONO shape: an ordinary mix near -0.7 dB, a low-end cancellation around 80 Hz,
    // and two bands with nothing to measure so the curve has to break rather than draw 0 dB.
    meter.mono_sum_band_count = (uint8_t) KIRIN_MONO_SUM_BAND_COUNT;
    meter.mono_sum_approximate_below_hz = 30.0f;
    for (size_t band = 0u; band < KIRIN_MONO_SUM_BAND_COUNT; ++band)
    {
        const float ratio = KIRIN_MONO_SUM_MAX_HZ / KIRIN_MONO_SUM_MIN_HZ;
        const float centreHz = KIRIN_MONO_SUM_MIN_HZ
            * std::pow (ratio, ((float) band + 0.5f) / (float) KIRIN_MONO_SUM_BAND_COUNT);
        const float octavesFrom80 = std::log2 (centreHz / 80.0f);
        meter.mono_sum_db[band] = -0.7f - 17.0f * std::exp (-octavesFrom80 * octavesFrom80 * 2.0f);
    }
    meter.mono_sum_db[1] = std::numeric_limits<float>::quiet_NaN();
    meter.mono_sum_db[2] = std::numeric_limits<float>::quiet_NaN();
    return meter;
}

/// Renders `observationCount` observations, each built by `observationAt`, which receives the
/// index oldest first. The default hands back the same snapshot every time.
juce::Image renderOverTime (int width, int height, int observationCount,
                            const std::function<KirinMeterSession (int)>& observationAt)
{
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
    auto& view = *viewHeap;
    view.setSize (width, height);
    view.setDomain (observatory::Domain::space);
    for (int observation = 0; observation < observationCount; ++observation)
    {
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.meter = observationAt (observation);
        frame.meter.observed_frames =
            frame.meter.observed_frames + (uint64_t) observation * 4'800u;
        frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
        view.setObservatoryFrame (frame, true);
    }
    juce::Image image (juce::Image::ARGB, width, height, true);
    juce::Graphics graphics (image);
    view.paintEntireComponent (graphics, true);
    return image;
}

juce::Image render (const KirinMeterSession& meter, int width, int height,
                    int observationCount = (int) mono_sum_history::capacity)
{
    const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
    auto& view = *viewHeap;
    view.setSize (width, height);
    view.setDomain (observatory::Domain::space);
    // Through setObservatoryFrame, which is the entry point the plug-in uses. Feeding the view by
    // setMeterSnapshot instead would exercise a path nothing ships, and did: the six-second field
    // was wired only there and would never have filled in the plug-in.
    //
    // Each call advances the 100 ms observation clock, so the field fills the way it does live
    // rather than from one repeated snapshot.
    for (int observation = 0; observation < observationCount; ++observation)
    {
        KirinObservatoryFrame frame {};
        frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
        frame.meter = meter;
        frame.meter.observed_frames = meter.observed_frames + (uint64_t) observation * 4'800u;
        frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
        view.setObservatoryFrame (frame, true);
    }
    juce::Image image (juce::Image::ARGB, width, height, true);
    juce::Graphics graphics (image);
    view.paintEntireComponent (graphics, true);
    return image;
}

int changedPixels (const juce::Image& first, const juce::Image& second)
{
    KIRIN_SPACE_REQUIRE (first.getBounds() == second.getBounds());
    int count = 0;
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            count += first.getPixelAt (x, y).getARGB()
                  != second.getPixelAt (x, y).getARGB();
    return count;
}
}

namespace
{
#include "MonoSparseBandContract.h"
void verifySpaceInkAndRim()
{
    // Uniform full density isolates the per-pixel alpha; an equally valid empty
    // density frame avoids text/status changes in the background control.
    auto full = fixture (false), blank = full;
    for (auto& bin : full.field_density) bin = 255u;
    for (auto& bin : blank.field_density) bin = 0u;
    for (const auto width : { 300, 375, 600, 900 })
    {
        const auto preset = observatory::presetForWidth (width);
        const auto context = presentation::forEditor (width, preset.height);
        const juce::Rectangle<int> panel { 0, 0, width, preset.height - 50 };
        const bool compact = ! observatory::isFullDensity (context.density);
        const auto paint = [&] (const auto& meter)
        {
            juce::Image image (juce::Image::ARGB, width, panel.getHeight(), true);
            juce::Graphics g (image);
            space_field::paint (g, panel, meter, {}, true, true, compact, context);
            return image;
        };
        const auto field = space_field::plotBounds (panel, compact, context);
        const int x = field.getX() + field.getWidth() / 3;
        const int y = field.getY() + field.getHeight() / 4;
        const auto background = paint (blank).getPixelAt (x, y);
        const auto measured = paint (full).getPixelAt (x, y);
        const auto expected = background.overlaidWith (
            COL_SPECTRUM_POST.interpolatedWith (COL_FLORA_BR, 0.40f).withAlpha (0.86f));
        KIRIN_SPACE_REQUIRE (std::abs (measured.getRed() - expected.getRed()) <= 12);
        KIRIN_SPACE_REQUIRE (std::abs (measured.getGreen() - expected.getGreen()) <= 12);
        KIRIN_SPACE_REQUIRE (std::abs (measured.getBlue() - expected.getBlue()) <= 12);
    }

    // No curve/history: the interior must be completely unmarked, while at
    // least one actual tick remains. This would catch either former full line.
    for (auto& value : blank.mono_sum_db)
        value = std::numeric_limits<float>::quiet_NaN();
    juce::Image rim (juce::Image::ARGB, 480, 250, true);
    juce::Graphics g (rim);
    mono_sum_curve::paint (g, rim.getBounds(), blank, {}, true, false, false,
                           presentation::forEditor (900, 600));
    const juce::Image::BitmapData pixels (rim, juce::Image::BitmapData::readOnly);
    for (int yy = 25; yy < 116; ++yy)
        for (int xx = 44; xx < 463; ++xx)
            KIRIN_SPACE_REQUIRE (pixels.getPixelColour (xx, yy).getAlpha() == 0u);
    // The curve has the whole height now (no field under it): -6 dB sits at its middle.
    for (int yy = 125; yy < 220; ++yy)
        for (int xx = 44; xx < 463; ++xx)
            KIRIN_SPACE_REQUIRE (pixels.getPixelColour (xx, yy).getAlpha() == 0u);
    bool tick = false;
    for (int yy = 113; yy < 124; ++yy)
        for (int xx = 30; xx < 36; ++xx)
            tick |= pixels.getPixelColour (xx, yy).getAlpha() != 0u;
    KIRIN_SPACE_REQUIRE (tick);

    verifySparseMonoBands (blank);

    // Too few cycles observed: the same value, drawn fainter, with no divider or mark.
    blank.mono_sum_approximate_below_hz = 100.0f;
    for (auto& value : blank.mono_sum_db)
        value = -12.0f;
    const juce::Colour panel { 0xff171410 };
    // At 125% as well: the change is one gradient, so no column may stand out of its neighbours.
    for (const float scale : { 1.0f, 1.25f, 1.5f })
    {
        juce::Image split (juce::Image::ARGB, juce::roundToInt (480.0f * scale), juce::roundToInt (250.0f * scale), true);
        juce::Graphics sg (split);
        sg.fillAll (panel);
        sg.addTransform (juce::AffineTransform::scale (scale));
        mono_sum_curve::paint (sg, { 0, 0, 480, 250 }, blank, {}, true, false, false, presentation::forEditor (900, 600));
        const auto light = [&] (float x, float y) { return (int) split.getPixelAt (juce::roundToInt (x * scale), juce::roundToInt (y * scale)).getRed() - (int) panel.getRed(); };
        const auto strongest = [&] (float x) {
            int most = 0; for (int yy = 140; yy < 200; ++yy) most = std::max (most, light (x, (float) yy)); return most;
        };
        KIRIN_SPACE_REQUIRE (strongest (80.0f) > 0);
        KIRIN_SPACE_REQUIRE (strongest (80.0f) < strongest (400.0f) * 3 / 4);
        KIRIN_SPACE_REQUIRE (light (80.0f, 90.0f) > 0 && light (80.0f, 90.0f) < light (400.0f, 90.0f) * 3 / 4);
        for (int xx = juce::roundToInt (50.0f * scale); xx < juce::roundToInt (440.0f * scale); ++xx)
        {
            const auto red = [&] (int column) { return (int) split.getPixelAt (column, juce::roundToInt (90.0f * scale)).getRed(); };
            KIRIN_SPACE_REQUIRE (red (xx) <= std::max (red (xx - 1), red (xx + 1)) + 4);
        }
    }
}

/// The split scale is the contract: the top half carries 0..-6 dB because that is where every
/// value a user acts on lives, and the bottom half carries -6..-24 dB.
void verifyMonoSumScale()
{
    const juce::Rectangle<float> plot { 0.0f, 100.0f, 200.0f, 80.0f };
    const auto top = mono_sum_curve::yForDb (0.0f, plot);
    const auto middle = mono_sum_curve::yForDb (KIRIN_MONO_SUM_DISPLAY_MIDPOINT_DB, plot);
    const auto floor = mono_sum_curve::yForDb (KIRIN_MONO_SUM_DISPLAY_FLOOR_DB, plot);
    KIRIN_SPACE_REQUIRE (std::abs (top - plot.getY()) < 0.01f);
    KIRIN_SPACE_REQUIRE (std::abs (middle - (plot.getY() + plot.getHeight() * 0.5f)) < 0.01f);
    KIRIN_SPACE_REQUIRE (std::abs (floor - plot.getBottom()) < 0.01f);

    // -3.01 dB is a hard-panned source and lands exactly halfway down the top half.
    const auto panned = mono_sum_curve::yForDb (-3.0103f, plot);
    const auto expected = plot.getY() + plot.getHeight() * 0.25f;
    KIRIN_SPACE_REQUIRE (std::abs (panned - expected) < 0.35f);

    // Beyond the scale the value stops at its edge rather than leaving the plot.
    KIRIN_SPACE_REQUIRE (mono_sum_curve::yForDb (-60.0f, plot) <= plot.getBottom() + 0.01f);
    KIRIN_SPACE_REQUIRE (mono_sum_curve::yForDb (5.0f, plot) >= plot.getY() - 0.01f);
}

KirinMeterSession flatMonoFixture (float db)
{
    auto meter = fixture (false);
    for (auto& value : meter.mono_sum_db)
        value = db;
    return meter;
}

/// The six-second ring stores exact observations and nothing else, and starts over rather than
/// mixing two timelines together.
void verifyMonoSumHistory()
{
    mono_sum_history::History history;
    KIRIN_SPACE_REQUIRE (history.empty());

    auto meter = fixture (false);
    meter.sample_rate = 48'000;
    meter.observed_frames = 4'800;
    KIRIN_SPACE_REQUIRE (history.append (meter));
    // The same observation arriving again is not a new row.
    KIRIN_SPACE_REQUIRE (! history.append (meter));
    KIRIN_SPACE_REQUIRE (history.size() == 1u);

    meter.observed_frames = 9'600;
    KIRIN_SPACE_REQUIRE (history.append (meter));
    KIRIN_SPACE_REQUIRE (history.size() == 2u);
    // Oldest first, so the newest reads zero and the one before it one observation older.
    KIRIN_SPACE_REQUIRE (std::abs (history.ageSeconds (1)) < 0.0001);
    KIRIN_SPACE_REQUIRE (std::abs (history.ageSeconds (0) - 0.1) < 0.0001);

    // Bands that were never measured are not a row.
    auto unmeasured = meter;
    unmeasured.observed_frames = 14'400;
    unmeasured.mono_sum_band_count = 0;
    KIRIN_SPACE_REQUIRE (! history.append (unmeasured));
    KIRIN_SPACE_REQUIRE (history.size() == 2u);

    // A reset, a rate change and a backwards clock each start the field over instead of placing
    // new observations against ages that no longer mean anything.
    for (const auto breakTimeline : { 0, 1, 2 })
    {
        mono_sum_history::History fresh;
        auto first = meter;
        first.observed_frames = 48'000;
        KIRIN_SPACE_REQUIRE (fresh.append (first));
        auto second = first;
        second.observed_frames = 52'800;
        if (breakTimeline == 0) second.generation = first.generation + 1;
        if (breakTimeline == 1) second.sample_rate = 96'000;
        if (breakTimeline == 2) second.observed_frames = 24'000;
        KIRIN_SPACE_REQUIRE (fresh.append (second));
        KIRIN_SPACE_REQUIRE (fresh.size() == 1u);
    }

    // Past capacity the ring keeps the newest six seconds.
    mono_sum_history::History rolling;
    for (uint64_t observation = 1; observation <= mono_sum_history::capacity * 2u; ++observation)
    {
        auto moment = meter;
        moment.observed_frames = observation * 4'800u;
        KIRIN_SPACE_REQUIRE (rolling.append (moment));
    }
    KIRIN_SPACE_REQUIRE (rolling.size() == mono_sum_history::capacity);
    KIRIN_SPACE_REQUIRE (rolling.ageSeconds (0)
                         <= mono_sum_history::seconds + 0.0001);
}

/// The six-second field under the curve was removed. Past observations must not reach the screen
/// while the latest one is the same, and the latest one still must.
void verifyMonoSumShowsTheLatestOnly()
{
    constexpr int kWidth = 900;
    constexpr int kHeight = 600;
    constexpr int kCount = (int) mono_sum_history::capacity;

    const auto flat = flatMonoFixture (0.0f);
    auto dipped = flat;
    for (size_t band = 10u; band < 16u; ++band)
        dipped.mono_sum_db[band] = -18.0f;

    const auto wasDipped = renderOverTime (kWidth, kHeight, kCount,
        [&] (int index) { return index < kCount / 2 ? dipped : flat; });
    const auto neverDipped = renderOverTime (kWidth, kHeight, kCount, [&] (int) { return flat; });
    KIRIN_SPACE_REQUIRE (changedPixels (wasDipped, neverDipped) == 0);

    const auto isDipped = renderOverTime (kWidth, kHeight, kCount,
        [&] (int index) { return index < kCount / 2 ? flat : dipped; });
    KIRIN_SPACE_REQUIRE (changedPixels (wasDipped, isDipped) > 100);

    const auto single = renderOverTime (kWidth, kHeight, 1, [&] (int) { return dipped; });
    const auto full = renderOverTime (kWidth, kHeight, kCount, [&] (int) { return dipped; });
    KIRIN_SPACE_REQUIRE (changedPixels (single, full) == 0);
}

/// The curve has to move with the value, stop where the scale stops, and break where a band was
/// not measured rather than drawing the one reading that means the band loses nothing.
void verifyMonoSumCurveRendering()
{
    // The editor that shows MONO. The smaller ones are covered by the size sweep below, which
    // requires them to be untouched by these same values.
    constexpr int kWidth = 900;
    constexpr int kHeight = 600;
    const auto identical = render (flatMonoFixture (0.0f), kWidth, kHeight);
    const auto panned = render (flatMonoFixture (-3.0103f), kWidth, kHeight);
    const auto collapsed = render (flatMonoFixture (KIRIN_MONO_SUM_DISPLAY_FLOOR_DB),
                                   kWidth, kHeight);
    KIRIN_SPACE_REQUIRE (changedPixels (identical, panned) > 100);
    KIRIN_SPACE_REQUIRE (changedPixels (panned, collapsed) > 100);

    // A band with nothing to measure leaves its column without a curve, while its neighbours keep
    // theirs. Both frames are otherwise the same, so the difference is the break itself.
    auto broken = flatMonoFixture (0.0f);
    for (size_t band = 12u; band < 20u; ++band)
        broken.mono_sum_db[band] = std::numeric_limits<float>::quiet_NaN();
    const auto withBreak = render (broken, kWidth, kHeight);
    KIRIN_SPACE_REQUIRE (changedPixels (identical, withBreak) > 40);

    // MONO is added only where it costs nothing. A size that does not show it has to be untouched
    // by the values rather than drawing a squashed plot. Both halves matter: a size that
    // half-draws it is worse than one that leaves it out.
    int showing = 0;
    for (const auto dimensions : {
             std::pair { 300, 200 }, std::pair { 375, 250 }, std::pair { 450, 300 },
             std::pair { 600, 400 }, std::pair { 900, 600 } })
    {
        const auto present = render (flatMonoFixture (-1.0f), dimensions.first, dimensions.second);
        const auto absent = render (flatMonoFixture (KIRIN_MONO_SUM_DISPLAY_FLOOR_DB),
                                    dimensions.first, dimensions.second);
        const auto difference = changedPixels (present, absent);
        KIRIN_SPACE_REQUIRE (difference == 0 || difference > 20);
        showing += difference > 0 ? 1 : 0;

        // The density scatter is what SPACE has always shown, and no size may have lost it.
        auto withoutField = flatMonoFixture (-1.0f);
        withoutField.field_observation_count = 0;
        KIRIN_SPACE_REQUIRE (changedPixels (present, render (withoutField, dimensions.first,
                                                             dimensions.second)) > 40);
    }
    // Only the editor with room for both shows MONO. Everywhere else SPACE is exactly the panel
    // that shipped before it, rather than a smaller scatter beside a squashed chart.
    KIRIN_SPACE_REQUIRE (showing == 1);

    // Mono input has no stereo to lose, so no curve is drawn and the state says why.
    auto monoInput = flatMonoFixture (-1.0f);
    monoInput.channels = 1;
    monoInput.mono_sum_band_count = 0;
    for (auto& value : monoInput.mono_sum_db)
        value = std::numeric_limits<float>::quiet_NaN();
    const auto withoutStereo = render (monoInput, kWidth, kHeight);
    KIRIN_SPACE_REQUIRE (changedPixels (render (flatMonoFixture (-1.0f), kWidth, kHeight),
                                        withoutStereo) > 100);
    KIRIN_SPACE_REQUIRE (! mono_sum_curve::hasBands (monoInput, true));
    KIRIN_SPACE_REQUIRE (mono_sum_curve::hasBands (flatMonoFixture (-1.0f), true));
    KIRIN_SPACE_REQUIRE (! mono_sum_curve::hasBands (flatMonoFixture (-1.0f), false));
}
}

void verifySpaceFieldContract()
{
    space_live_contract::verify();
    space_live_contract::verifyRendering (fixture (false));
    verifySpaceInkAndRim();
    verifySpaceDirection (fixture (false));
    verifySpaceNoInput (fixture (false));
    verifySpaceAutoScale();
    verifyMonoSumScale();
    verifyMonoSumHistory();
    verifyMonoSumShowsTheLatestOnly();
    verifyMonoSumCurveRendering();
    const auto mid = fixture (false);
    const auto side = fixture (true);
    const auto midImage = render (mid, 600, 400);
    const auto sideImage = render (side, 600, 400);
    KIRIN_SPACE_REQUIRE (changedPixels (midImage, sideImage) > 500);
    const auto outputDirectory = juce::SystemStats::getEnvironmentVariable (
        "KIRIN_HYPHA_SPACE_TEST_DIR", {});

    for (const auto dimensions : {
             std::pair { 300, 200 }, std::pair { 375, 250 },
             std::pair { 450, 300 }, std::pair { 600, 400 },
             std::pair { 900, 600 } })
    {
        const auto image = render (mid, dimensions.first, dimensions.second);
        int visible = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                visible += image.getPixelAt (x, y).getAlpha() > 0 ? 1 : 0;
        KIRIN_SPACE_REQUIRE (visible == image.getWidth() * image.getHeight());
        if (outputDirectory.isNotEmpty())
        {
            const auto directory = juce::File (outputDirectory);
            KIRIN_SPACE_REQUIRE (directory.createDirectory().wasOk());
            const auto file = directory.getChildFile (
                "hypha-space-" + juce::String (dimensions.first) + "x"
                + juce::String (dimensions.second) + ".png");
            auto output = file.createOutputStream();
            KIRIN_SPACE_REQUIRE (output != nullptr);
            KIRIN_SPACE_REQUIRE (
                juce::PNGImageFormat().writeImageToStream (image, *output));
        }
    }

    auto mono = mid;
    mono.channels = 1;
    mono.field_size = 0;
    mono.field_observation_count = 0;
    KIRIN_SPACE_REQUIRE (changedPixels (midImage, render (mono, 600, 400)) > 300);

    // The editor keeps its View and backing surface between timer ticks, so the gate has to
    // measure the repaint alone. Building a View and a fresh surface inside the loop measured
    // construction as well and reported about twice the production cost, which both hides a real
    // repaint regression and would fail the gate for work the plug-in never repeats.
    constexpr int warmupIterations = 3;
    constexpr int paintIterations = 30;
    // An open editor holds the material cache (HyphaMaterialCache.h), so its steady repaint draws
    // the static panels and wells from images. The gate measures that repaint.
    material_cache::Lifetime editorMaterial;
    const std::unique_ptr<observatory::View> steadyHeap (new observatory::View(observatory::Role::post));
    auto& steady = *steadyHeap;
    steady.setSize (600, 400);
    steady.setDomain (observatory::Domain::space);
    steady.setMeterSnapshot (mid, true);
    juce::Image surface (juce::Image::ARGB, 600, 400, true);
    const auto repaint = [&steady, &surface] {
        juce::Graphics graphics (surface);
        steady.paintEntireComponent (graphics, true);
    };
    for (int index = 0; index < warmupIterations; ++index)
        repaint();

    const double startedMs = juce::Time::getMillisecondCounterHiRes();
    for (int index = 0; index < paintIterations; ++index)
        repaint();
    const double paintMs = (juce::Time::getMillisecondCounterHiRes() - startedMs)
                         / paintIterations;
    std::cout << "SPACE density paint: " << paintMs << " ms/frame\n";
    KIRIN_SPACE_REQUIRE (paintMs < 12.0);

    const auto outputPath = juce::SystemStats::getEnvironmentVariable (
        "KIRIN_HYPHA_SPACE_TEST_PNG", {});
    if (outputPath.isNotEmpty())
    {
        auto output = juce::File (outputPath).createOutputStream();
        KIRIN_SPACE_REQUIRE (output != nullptr);
        KIRIN_SPACE_REQUIRE (
            juce::PNGImageFormat().writeImageToStream (midImage, *output));
    }
}
}
