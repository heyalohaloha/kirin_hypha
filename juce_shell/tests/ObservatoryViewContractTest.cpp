#include <memory>
#include "ObservatoryViewContractTest.h"
#include "UiRefinementContract.h"
#include "ObservatoryCaptureContractTest.h"
#include "JungleAppearanceContractTest.h"
#include "LevelStripScaleContract.h"
#include "SurroundObservatoryContractTest.h"
#include "LiveCompareFooterContractTest.h"
#include "LevelPublicationContract.h"
#include "LraStateBoundsContract.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaLevelStoppedLra.h"
#include "../src/HyphaSpectrumComponent.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>
namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Observatory view contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_OBSERVATORY_REQUIRE(expression) require ((expression), #expression, __LINE__)

bool sameRgbWithin (juce::Colour actual, juce::Colour expected, int tolerance) noexcept
{
    return std::abs (static_cast<int> (actual.getRed())
                     - static_cast<int> (expected.getRed())) <= tolerance
        && std::abs (static_cast<int> (actual.getGreen())
                     - static_cast<int> (expected.getGreen())) <= tolerance
        && std::abs (static_cast<int> (actual.getBlue())
                     - static_cast<int> (expected.getBlue())) <= tolerance;
}

KirinMeterSession activeMeter()
{
    KirinMeterSession meter {};
    meter.generation = 7;
    meter.active_frames = 48'000 * 272;
    meter.observed_frames = meter.active_frames;
    meter.sample_rate = 48'000;
    meter.state = KIRIN_METER_SESSION_ACTIVE;
    meter.lufs_m = -13.8;
    meter.lufs_s = -14.2;
    meter.lufs_i = -14.3;
    meter.lra = 6.4;
    meter.true_peak = -3.6;
    meter.max_true_peak = -1.2;
    meter.max_lufs_m = -10.6;
    meter.plr = 13.1;
    meter.channels = 2;
    meter.balance_state = KIRIN_BALANCE_NUMERIC;
    meter.sample_peak_dbfs[0] = -5.1;
    meter.sample_peak_dbfs[1] = -5.7;
    meter.sample_peak_hold_dbfs[0] = -2.8;
    meter.sample_peak_hold_dbfs[1] = -3.0;
    meter.channel_true_peak_dbtp[0] = -14.5;
    meter.channel_true_peak_dbtp[1] = -114.5;
    meter.channel_max_true_peak_dbtp[0] = -1.2;
    meter.channel_max_true_peak_dbtp[1] = -1.5;
    meter.clip_events[0] = 2;
    meter.clip_events[1] = 1;
    meter.balance_db = 0.7;
    meter.correlation = 0.82;
    meter.field_size = KIRIN_STEREO_FIELD_SIZE;
    meter.field_observation_count = 30;
    constexpr size_t fieldCentre = KIRIN_STEREO_FIELD_SIZE / 2u;
    for (size_t offset = 2u; offset < KIRIN_STEREO_FIELD_SIZE - 2u; ++offset)
    {
        const int distance = std::abs (static_cast<int> (offset)
                                      - static_cast<int> (fieldCentre));
        meter.field_density[offset * KIRIN_STEREO_FIELD_SIZE + fieldCentre]
            = static_cast<uint8_t> (juce::jmax (42, 255 - distance * 16));
    }
    return meter;
}
KirinWatchDisplay activeWatch()
{
    KirinWatchDisplay watch {};
    watch.current.lufs_m = -13.8;
    watch.current.lufs_s = -14.2;
    watch.current.true_peak = -3.6;
    watch.current.crest = 12.7;
    watch.maximum.lufs_m = -9.4;
    watch.maximum.lufs_s = -10.1;
    watch.maximum.true_peak = -1.2;
    watch.maximum.crest = 16.3;
    return watch;
}
KirinDelta activeDelta()
{
    KirinDelta delta {};
    delta.mode = KIRIN_DELTA_MODE_ACTIVE;
    delta.lufs = 1.1;
    delta.lufs_s = 0.8;
    delta.true_peak = 0.4;
    delta.crest = -1.6;
    return delta;
}
KirinObservatoryFrame activeFrame()
{
    KirinObservatoryFrame frame {};
    frame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    frame.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    frame.lra_state = KIRIN_LRA_READY;
    frame.delta_available = 1u;
    frame.comparison_state = KIRIN_COMPARISON_STATE_ACTIVE; frame.comparison_reason = KIRIN_COMPARISON_REASON_NONE;
    frame.comparison_generation = 1u; frame.comparison_identity = 1u;
    frame.lra_elapsed_seconds = 272.0;
    frame.meter = activeMeter();
    frame.delta = activeDelta();
    return frame;
}

std::vector<KirinMeterHistoryEntry> historyFixture()
{
    std::vector<KirinMeterHistoryEntry> result (90);
    for (size_t index = 0; index < result.size(); ++index)
    {
        auto& entry = result[index];
        entry.generation = 7;
        entry.run_id = index < 44 ? 1 : 2;
        entry.first_observed_frames = index * 4'800;
        entry.last_observed_frames = entry.first_observed_frames + 4'799;
        entry.first_timeline_endpoint_samples = static_cast<int64_t> (entry.first_observed_frames);
        entry.last_timeline_endpoint_samples = static_cast<int64_t> (entry.last_observed_frames);
        entry.observation_count = 1;
        entry.resolution = KIRIN_METER_HISTORY_10_HZ;
        entry.clip_event_count[0] = index == 22u ? 1u : 0u;
        entry.clip_event_count[1] = index == 70u ? 1u : 0u;
        const auto wave = std::sin (static_cast<double> (index) * 0.24);
        entry.lufs_m.min = entry.lufs_m.max = entry.lufs_m.mean = -22.0 + 3.2 * wave;
        entry.lufs_s.min = entry.lufs_s.max = entry.lufs_s.mean = -20.0 + 2.0 * wave;
        const auto peak = index == 22u ? -1.6
                        : index == 70u ? -1.2 : -5.0 + wave;
        entry.true_peak.min = entry.true_peak.max = entry.true_peak.mean = peak;
        entry.correlation.min = entry.correlation.max = entry.correlation.mean = 0.8;
        entry.psr.min = entry.psr.max = entry.psr.mean = 9.0 + 1.5 * wave;
    }
    return result;
}
juce::Image render (observatory::View& view)
{
    juce::Image image (juce::Image::ARGB, view.getWidth(), view.getHeight(), true);
    juce::Graphics graphics (image);
    view.paintEntireComponent (graphics, true);
    return image;
}
int differentPixels (const juce::Image& left, const juce::Image& right)
{
    KIRIN_OBSERVATORY_REQUIRE (left.getBounds() == right.getBounds());
    int count = 0;
    for (int y = 0; y < left.getHeight(); ++y)
        for (int x = 0; x < left.getWidth(); ++x)
            count += left.getPixelAt (x, y).getARGB() != right.getPixelAt (x, y).getARGB();
    return count;
}
void verifyGuideEmphasisSwitch()
{
    auto view = std::make_unique<observatory::View> (observatory::Role::pre);
    view->setSize (900, 600);
    auto* button = dynamic_cast<juce::Button*> (&view->guideDetailsAnchor());
    KIRIN_OBSERVATORY_REQUIRE (button != nullptr);
    for (const bool emphasized : { false, true, true, false })
    {
        view->setGuide ("MASKING", "3150-3700 HZ", emphasized);
        KIRIN_OBSERVATORY_REQUIRE (button->getToggleState() == emphasized);
        const auto area = view->guideBounds();
        KIRIN_OBSERVATORY_REQUIRE (! area.isEmpty());
        const auto first = render (*view).getClippedImage (area);
        const auto second = render (*view).getClippedImage (area);
        KIRIN_OBSERVATORY_REQUIRE (differentPixels (first, second) == 0);
    }
}

void verifyRoleAtEverySize (observatory::Role role,
                            const KirinMeterSession& meter,
                            const std::vector<KirinMeterHistoryEntry>& history)
{
    if (role == observatory::Role::pre) verifyGuideEmphasisSwitch();
    for (const auto preset : observatory::sizePresets)
    {
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(role));
        auto& view = *viewHeap;
        view.setLocalBlindEntryEnabled (role == observatory::Role::post);
        view.setSize (preset.width, preset.height);
        KIRIN_OBSERVATORY_REQUIRE (
            view.inspectionCockpit()
            == (preset.density == observatory::Density::inspection));
        view.setConnection (role == observatory::Role::post ? "PAIR DRUM" : "SOURCE PRE",
                            COL_LED_BLUE,
                            role == observatory::Role::post
                                ? observatory::ConnectionState::paired
                                : observatory::ConnectionState::source);
        view.setGuide ("MASKING 03:18", "3150-3700 HZ", true);
        view.setMeterSnapshot (meter, true);
        view.setWatchDisplay (activeWatch(), true);
        view.setHistory (history);
        if (role == observatory::Role::post)
        {
            view.setDomain (observatory::Domain::frequency);
            view.setDeltaTargetEnabled (false);
            KIRIN_OBSERVATORY_REQUIRE (! view.deltaTargetControlEnabledForTest());
            view.setDeltaTargetEnabled (true);
        }
        for (const auto domain : {
                 observatory::Domain::level, observatory::Domain::time,
                 observatory::Domain::frequency, observatory::Domain::space,
                 observatory::Domain::reference })
        {
            view.setDomain (domain);
            const auto body = view.bodyBounds();
            KIRIN_OBSERVATORY_REQUIRE (! body.isEmpty());
            KIRIN_OBSERVATORY_REQUIRE (view.getLocalBounds().contains (body));
            const auto image = render (view);
            const auto previewPath = juce::SystemStats::getEnvironmentVariable (
                "KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR", {});
            if (previewPath.isNotEmpty())
            {
                auto output = juce::File (previewPath).getChildFile (
                    juce::String (role == observatory::Role::pre ? "pre" : "post")
                    + "-domain-" + juce::String (static_cast<int> (domain))
                    + "-" + juce::String (preset.width) + ".png").createOutputStream();
                KIRIN_OBSERVATORY_REQUIRE (output != nullptr && output->setPosition (0) && output->truncate().wasOk());
                KIRIN_OBSERVATORY_REQUIRE (juce::PNGImageFormat().writeImageToStream (image, *output));
            }
            KIRIN_OBSERVATORY_REQUIRE (image.getPixelAt (0, 0).getAlpha() != 0);
            KIRIN_OBSERVATORY_REQUIRE (image.getPixelAt (
                body.getCentreX(), body.getCentreY()).getAlpha() != 0);
            if (domain == observatory::Domain::level)
            {
                auto noClipsMeter = meter;
                noClipsMeter.clip_events[0] = 0;
                noClipsMeter.clip_events[1] = 0;
                view.setMeterSnapshot (noClipsMeter, true);
                const auto clipPixels = differentPixels (image, render (view));
                KIRIN_OBSERVATORY_REQUIRE (
                    observatory::isCompactMeter (preset) ? clipPixels == 0 : clipPixels > 8);
                view.setMeterSnapshot (meter, true);
                auto alternateWatch = activeWatch();
                if (observatory::isCompactMeter (preset))
                    alternateWatch.current.lufs_s -= 6.0; // the compact meter reads S
                else
                {
                    alternateWatch.current.crest += 5.0; // TRACK reads CREST large
                    alternateWatch.current.psr += 5.0;   // 2MIX reads PSR in its row
                }
                view.setWatchDisplay (alternateWatch, true);
                KIRIN_OBSERVATORY_REQUIRE (differentPixels (image, render (view)) > 8);
                view.setWatchDisplay (activeWatch(), true);
                auto alternateIntegrated = meter;
                alternateIntegrated.lufs_i = -6.4;
                view.setMeterSnapshot (alternateIntegrated, true);
                KIRIN_OBSERVATORY_REQUIRE (differentPixels (image, render (view)) > 8);
                view.setMeterSnapshot (meter, true);
            }
        }
    }
}
}

}
#include "ObservatoryBackdropContract.h"
#include "ObservatoryDomainBedContract.h"
#include "ObservatorySpecimenContract.h"
namespace hypha::tests
{
void writeFrequencyObservatoryPreview (const KirinSpectrumView& snapshot)
{
    const auto outputPath = juce::SystemStats::getEnvironmentVariable (
        "KIRIN_HYPHA_FREQ_OBSERVATORY_OUTPUT", {});
    if (outputPath.isEmpty())
        return;
    const std::unique_ptr<observatory::View> shellHeap (new observatory::View(observatory::Role::post));
    auto& shell = *shellHeap;
    shell.setSize (600, 400);
    shell.setDomain (observatory::Domain::frequency);
    shell.setConnection ("PAIR DRUM", COL_LED_BLUE, observatory::ConnectionState::paired);
    shell.setGuide ("OS GUIDE  MASKING 03:18", "3150-3700 HZ", true);
    auto meter = activeMeter();
    shell.setMeterSnapshot (meter, true);
    juce::Image composed (juce::Image::ARGB, 600, 400, true);
    juce::Graphics composedGraphics (composed);
    shell.paintEntireComponent (composedGraphics, true);

    SpectrumComponent frequencyBody;
    frequencyBody.setPresentationContext (presentation::forEditor (600, 400));
    frequencyBody.setSignalActive (true);
    const auto body = shell.bodyBounds();
    frequencyBody.setSize (body.getWidth(), body.getHeight());
    frequencyBody.setAbsoluteObservation (true);
    frequencyBody.setSnapshot (snapshot);
    guide_frequency::Overlay overlay;
    overlay.count = 1;
    overlay.bands[0].emphasis = guide_frequency::Emphasis::active;
    overlay.bands[0].lowHz = 3'150.0;
    overlay.bands[0].highHz = 3'700.0;
    frequencyBody.setGuideFrequencyOverlay (overlay);
    {
        juce::Graphics::ScopedSaveState saved (composedGraphics);
        composedGraphics.addTransform (juce::AffineTransform::translation (
            static_cast<float> (body.getX()), static_cast<float> (body.getY())));
        frequencyBody.paintEntireComponent (composedGraphics, true);
    }

    auto output = juce::File (outputPath).createOutputStream();
    KIRIN_OBSERVATORY_REQUIRE (output != nullptr && output->setPosition (0) && output->truncate().wasOk());
    KIRIN_OBSERVATORY_REQUIRE (
        juce::PNGImageFormat().writeImageToStream (composed, *output));
}
#include "ObservatoryShownStateFixture.h"
}
