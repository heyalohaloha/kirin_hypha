#include <memory>
#include "SpectrumInteractionContractTest.h"
#include "SpectrumComparisonStatusContractTest.h"
#include "SpectrumFocusClearPriorityTest.h"
#include "../src/HyphaAnalysisUiText.h"
#include "../src/HyphaSpectrumGeometry.h"
#include "../src/HyphaSpectrumUiContract.h"
#include "../src/HyphaUiContract.h"

#include <cstdlib>
#include <cmath>
#include <iostream>

namespace hypha::tests
{
namespace
{
    void require (bool condition, const char* expression, int line)
    {
        if (condition)
            return;
        std::cerr << "Spectrum interaction contract failed at line " << line
                  << ": " << expression << '\n';
        std::exit (EXIT_FAILURE);
    }

   #define KIRIN_INTERACTION_REQUIRE(expression) require ((expression), #expression, __LINE__)
    int countDifferentPixels (const juce::Image& a, const juce::Image& b)
    {
        KIRIN_INTERACTION_REQUIRE (a.getBounds() == b.getBounds());
        int count = 0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y).getARGB() != b.getPixelAt (x, y).getARGB())
                    ++count;
        return count;
    }
    int countDifferentPixelsOutsideColumns (const juce::Image& a,
                                            const juce::Image& b,
                                            juce::Rectangle<int> requested,
                                            float firstExcludedX,
                                            float secondExcludedX,
                                            float exclusionRadius)
    {
        KIRIN_INTERACTION_REQUIRE (a.getBounds() == b.getBounds());
        const auto area = requested.getIntersection (a.getBounds());
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (std::abs ((float) x - firstExcludedX) > exclusionRadius
                    && std::abs ((float) x - secondExcludedX) > exclusionRadius
                    && a.getPixelAt (x, y).getARGB() != b.getPixelAt (x, y).getARGB())
                    ++count;
        return count;
    }
    int countWarmChangedPixels (const juce::Image& withMark,
                                const juce::Image& withoutMark,
                                juce::Rectangle<int> requested)
    {
        KIRIN_INTERACTION_REQUIRE (withMark.getBounds() == withoutMark.getBounds());
        const auto area = requested.getIntersection (withMark.getBounds());
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
        {
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto marked = withMark.getPixelAt (x, y);
                if (marked.getARGB() != withoutMark.getPixelAt (x, y).getARGB()
                    && (int) marked.getRed() > (int) marked.getBlue() + 18
                    && (int) marked.getGreen() > (int) marked.getBlue() + 8)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    int countWarmPixels (const juce::Image& image, juce::Rectangle<int> requested)
    {
        const auto area = requested.getIntersection (image.getBounds());
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto pixel = image.getPixelAt (x, y);
                if ((int) pixel.getRed() > (int) pixel.getBlue() + 18
                    && (int) pixel.getGreen() > (int) pixel.getBlue() + 8)
                {
                    ++count;
                }
            }
        return count;
    }

    void writeReviewImage (const juce::Image& image, const char* environmentVariable)
    {
        const auto path = juce::SystemStats::getEnvironmentVariable (
            environmentVariable, {});
        if (path.isEmpty())
            return;
        auto output = juce::File (path).createOutputStream();
        KIRIN_INTERACTION_REQUIRE (output != nullptr);
        KIRIN_INTERACTION_REQUIRE (
            juce::PNGImageFormat().writeImageToStream (image, *output));
    }

    juce::MouseEvent mouseEvent (juce::Component& component,
                                  float x,
                                  float y,
                                  juce::Time eventTime)
    {
        return {
            juce::Desktop::getInstance().getMainMouseSource(),
            { x, y }, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &component, &component, eventTime,
            { x, y }, eventTime, 0, false
        };
    }
}

void verifySpectrumInteractionContract (SpectrumComponent& spectrum,
                                        const KirinSpectrumView& snapshot,
                                        int width,
                                        int height,
                                        juce::Time eventTime)
{
    namespace ui = ui_contract;
    const auto componentBounds = juce::Rectangle<float> (
        0.0f, 0.0f, (float) width, (float) height);
    const auto outerPlot = spectrum_geometry::plotBoundsFor (componentBounds);
    const float scale = spectrum_geometry::visualScaleFor (componentBounds);
    const auto markBounds = spectrum_geometry::markBoundsFor (outerPlot, scale);
    const float controlY = markBounds.getCentreY();
    const float markX = markBounds.getCentreX();

    KirinPsbView psbCurrent {};
    psbCurrent.status = KIRIN_SPECTRUM_ACTIVE;
    psbCurrent.has_data = 1;
    psbCurrent.channels = 2;
    psbCurrent.sample_rate = 48'000;
    psbCurrent.aperture_samples = 4'800;
    psbCurrent.presentation_end_samples = 4'800;
    for (size_t index = 0; index < 20; ++index)
    {
        psbCurrent.shares[index] = 0.05;
    }
    spectrum.setAbsoluteObservation (true);
    spectrum.setSignalActive (true);
    const auto psbToggle = spectrum_geometry::subviewBoundsFor (outerPlot, scale);
    juce::Image spectrumImage (juce::Image::ARGB, width, height, true);
    { juce::Graphics graphics (spectrumImage); spectrum.paintEntireComponent (graphics, true); }
    spectrum.mouseDown (mouseEvent (
        spectrum, psbToggle.getCentreX(), psbToggle.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE (spectrum.isPsbObservationForTest());
    spectrum.setPsbSnapshot (psbCurrent);
    juce::Image psbImage (juce::Image::ARGB, width, height, true);
    { juce::Graphics graphics (psbImage); spectrum.paintEntireComponent (graphics, true); }
    KIRIN_INTERACTION_REQUIRE (countDifferentPixels (spectrumImage, psbImage) > 100);
    spectrum.mouseDown (mouseEvent (
        spectrum, psbToggle.getCentreX(), psbToggle.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE (! spectrum.isPsbObservationForTest());
    spectrum.setAbsoluteObservation (false);
    spectrum.mouseDown (mouseEvent (spectrum, markX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (! spectrum.hasMark()); // Switched worker has not published yet.
    spectrum.setSnapshot (snapshot);

    SpectrumComponent bandMappingSpectrum;
    bandMappingSpectrum.setSignalActive (true);
    bandMappingSpectrum.setSize (width, height);
    bandMappingSpectrum.setSnapshot (snapshot);
    const auto mappingPlot = spectrum_geometry::dataPlotBoundsFor (componentBounds);
    bandMappingSpectrum.mouseMove (mouseEvent (
        bandMappingSpectrum, mappingPlot.getX(), mappingPlot.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE ( // a matched delta adds the band-trust line (HN 207)
        bandMappingSpectrum.getTooltip().startsWith (analysis_ui::approximateFrequencyTooltip()));
    bandMappingSpectrum.mouseExit (mouseEvent (
        bandMappingSpectrum, mappingPlot.getX(), mappingPlot.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE (bandMappingSpectrum.getTooltip().isEmpty());
    const auto midTooltipBounds = spectrum_geometry::displayModeBoundsFor (1u, outerPlot, scale);
    bandMappingSpectrum.mouseMove (mouseEvent (
        bandMappingSpectrum, midTooltipBounds.getCentreX(), midTooltipBounds.getCentreY(),
        eventTime));
    KIRIN_INTERACTION_REQUIRE (
        bandMappingSpectrum.getTooltip() == analysis_ui::channelModeTooltip (1u));
    bandMappingSpectrum.mouseMove (mouseEvent (
        bandMappingSpectrum, markX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (
        bandMappingSpectrum.getTooltip() == analysis_ui::markTooltip (false));
    bandMappingSpectrum.mouseDown (mouseEvent (
        bandMappingSpectrum, mappingPlot.getX(), mappingPlot.getCentreY(), eventTime));
    const float firstCentreFrequency = spectrum_geometry::frequencyForNormalisedX (
        spectrum_geometry::bandCentreNormalisedX (0u), snapshot.min_hz, snapshot.max_hz);
    KIRIN_INTERACTION_REQUIRE (std::abs (
        bandMappingSpectrum.focusLockFrequencyHz() - firstCentreFrequency) < 0.001f);
    const auto lockedMappingPlot = spectrum_geometry::dataPlotBoundsFor (componentBounds, true, 96.0f, false); // Δ の図の枠
    bandMappingSpectrum.mouseDown (mouseEvent (
        bandMappingSpectrum, lockedMappingPlot.getRight() - 0.01f,
        lockedMappingPlot.getCentreY(), eventTime));
    const float lastCentreFrequency = spectrum_geometry::frequencyForNormalisedX (
        spectrum_geometry::bandCentreNormalisedX (KIRIN_SPECTRUM_BAND_COUNT - 1u),
        snapshot.min_hz, snapshot.max_hz);
    KIRIN_INTERACTION_REQUIRE (std::abs (
        bandMappingSpectrum.focusLockFrequencyHz() - lastCentreFrequency) < 0.1f);

    verifyFocusClearPriority (bandMappingSpectrum, outerPlot, scale, eventTime);

    KirinSpectrumView invalidLayout = snapshot;
    --invalidLayout.aperture_samples;
    SpectrumComponent failClosedSpectrum;
    failClosedSpectrum.setSignalActive (true);
    failClosedSpectrum.setSize (width, height);
    failClosedSpectrum.setSnapshot (invalidLayout);
    KIRIN_INTERACTION_REQUIRE (failClosedSpectrum.focusTrailSizeForTest() == 0u);

    spectrum.mouseDown (mouseEvent (spectrum, markX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (spectrum.hasMark());

    KirinSpectrumView movedSnapshot = snapshot;
    for (size_t index = 0; index < KIRIN_SPECTRUM_BAND_COUNT; ++index)
        movedSnapshot.display_db[index] *= -0.55f;
    spectrum.setSnapshot (movedSnapshot);
    KIRIN_INTERACTION_REQUIRE (spectrum.hasMark());
    juce::Image withMark (
        juce::Image::ARGB, spectrum.getWidth(), spectrum.getHeight(), true);
    {
        juce::Graphics graphics (withMark);
        spectrum.paintEntireComponent (graphics, true);
    }
    writeReviewImage (
        withMark,
        scale < 1.125f ? "KIRIN_UI_MARK_OUTPUT"
          : scale < 1.375f ? "KIRIN_UI_MARK_OUTPUT_MEDIUM"
                           : "KIRIN_UI_MARK_OUTPUT_LARGE");

    verifySpectrumComparisonStatusContract (spectrum);
    const float markClearX = spectrum_geometry::markClearBoundsFor (
        markBounds, scale).getCentreX();
    spectrum.mouseDown (mouseEvent (spectrum, markClearX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (! spectrum.hasMark());
    juce::Image afterMarkClear (
        juce::Image::ARGB, spectrum.getWidth(), spectrum.getHeight(), true);
    {
        juce::Graphics graphics (afterMarkClear);
        spectrum.paintEntireComponent (graphics, true);
    }
    KIRIN_INTERACTION_REQUIRE (countDifferentPixels (withMark, afterMarkClear) > 40);
    const auto dataPlot = spectrum_geometry::dataPlotBoundsFor (
        componentBounds).toNearestInt();
    const auto markButton = markBounds.toNearestInt();
    KIRIN_INTERACTION_REQUIRE (
        countWarmChangedPixels (withMark, afterMarkClear, dataPlot) > 20);
    KIRIN_INTERACTION_REQUIRE (
        countWarmChangedPixels (withMark, afterMarkClear, markButton) > 8);
    KIRIN_INTERACTION_REQUIRE (countWarmPixels (afterMarkClear, markButton) > 8);
    spectrum.mouseDown (mouseEvent (spectrum, markX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (spectrum.hasMark());
    const float retainedFocusX = static_cast<float> (dataPlot.getCentreX());
    spectrum.mouseDown (mouseEvent (
        spectrum, retainedFocusX, static_cast<float> (dataPlot.getCentreY()), eventTime));
    KIRIN_INTERACTION_REQUIRE (spectrum.hasFocusLock());
    const float retainedFrequency = spectrum.focusLockFrequencyHz();
    const size_t retainedTrailSize = spectrum.focusTrailSizeForTest();
    KirinSpectrumView warmingSnapshot = movedSnapshot;
    warmingSnapshot.status = KIRIN_SPECTRUM_WARMING_UP;
    warmingSnapshot.has_data = 0u;
    spectrum.setSnapshot (warmingSnapshot);
    KIRIN_INTERACTION_REQUIRE (spectrum.hasMark());
    KIRIN_INTERACTION_REQUIRE (spectrum.hasFocusLock());
    KIRIN_INTERACTION_REQUIRE (
        std::abs (spectrum.focusLockFrequencyHz() - retainedFrequency) < 1.0e-4f);
    KIRIN_INTERACTION_REQUIRE (
        spectrum.focusTrailSizeForTest() == retainedTrailSize);
    spectrum.setSnapshot (snapshot);
    KIRIN_INTERACTION_REQUIRE (spectrum.hasMark());
    KIRIN_INTERACTION_REQUIRE (spectrum.hasFocusLock());
    KIRIN_INTERACTION_REQUIRE (
        spectrum.focusTrailSizeForTest() == retainedTrailSize);
    KirinSpectrumView nextEndpoint = snapshot;
    nextEndpoint.presentation_end_samples += 1'600;
    spectrum.setSnapshot (nextEndpoint);
    KIRIN_INTERACTION_REQUIRE (spectrum.focusTrailSizeForTest() == 2u);
    KirinSpectrumView skippedEndpoint = nextEndpoint;
    skippedEndpoint.presentation_end_samples += 3'200;
    spectrum.setSnapshot (skippedEndpoint);
    KIRIN_INTERACTION_REQUIRE (spectrum.focusTrailSizeForTest() == 3u);

    SpectrumComponent recoveredSpectrum;
    recoveredSpectrum.setSignalActive (true);
    recoveredSpectrum.setSize (width, height);
    auto recoveryHeap = std::make_unique<KirinSpectrumBatch>();
    auto& recovery = *recoveryHeap;
    recovery.count = 4u;
    for (uint32_t index = 0u; index < recovery.count; ++index)
    {
        recovery.frames[index] = snapshot;
        recovery.frames[index].presentation_end_samples += 1'600 * index;
        recovery.frames[index].display_db[0] += (float) index;
        recovery.frames[index].post_dbfs[0] += (float) index;
    }
    recovery.latest = recovery.frames[recovery.count - 1u];
    recoveredSpectrum.setBatch (recovery);
    KIRIN_INTERACTION_REQUIRE (recoveredSpectrum.focusTrailSizeForTest() == 4u);
    const auto recoveredPlot = spectrum_geometry::dataPlotBoundsFor (componentBounds);
    const float lockedX = juce::jmap (
        0.25f, recoveredPlot.getX(), recoveredPlot.getRight());
    const float movedHoverX = juce::jmap (
        0.75f, recoveredPlot.getX(), recoveredPlot.getRight());
    recoveredSpectrum.mouseDown (mouseEvent (
        recoveredSpectrum, lockedX, recoveredPlot.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE (recoveredSpectrum.hasFocusLock());
    const float lockedFrequency = recoveredSpectrum.focusLockFrequencyHz();
    const auto recoveredLockedPlot = spectrum_geometry::dataPlotBoundsFor (componentBounds, true);
    juce::Image trailAtLock (
        juce::Image::ARGB, recoveredSpectrum.getWidth(), recoveredSpectrum.getHeight(), true);
    {
        juce::Graphics graphics (trailAtLock);
        recoveredSpectrum.paintEntireComponent (graphics, true);
    }
    recoveredSpectrum.mouseMove (mouseEvent (
        recoveredSpectrum, movedHoverX, recoveredLockedPlot.getCentreY(), eventTime));
    KIRIN_INTERACTION_REQUIRE (
        std::abs (recoveredSpectrum.focusLockFrequencyHz() - lockedFrequency) < 1.0e-4f);
    juce::Image trailAfterHoverMove (
        juce::Image::ARGB, recoveredSpectrum.getWidth(), recoveredSpectrum.getHeight(), true);
    {
        juce::Graphics graphics (trailAfterHoverMove);
        recoveredSpectrum.paintEntireComponent (graphics, true);
    }
    KIRIN_INTERACTION_REQUIRE (
        countDifferentPixelsOutsideColumns (
            trailAtLock, trailAfterHoverMove,
            spectrum_geometry::focusTrailBoundsFor (componentBounds).toNearestInt(),
            lockedX, movedHoverX, 8.0f * scale) == 0);
    auto invalidRecoveryHeap = std::make_unique<KirinSpectrumBatch>( recovery);
    auto& invalidRecovery = *invalidRecoveryHeap;
    invalidRecovery.frames[2].presentation_end_samples
        = invalidRecovery.frames[1].presentation_end_samples;
    recoveredSpectrum.setBatch (invalidRecovery);
    KIRIN_INTERACTION_REQUIRE (recoveredSpectrum.focusTrailSizeForTest() == 4u);

    auto backwardsRecoveryHeap = std::make_unique<KirinSpectrumBatch>();
    auto& backwardsRecovery = *backwardsRecoveryHeap;
    backwardsRecovery.count = 3u;
    const int64_t backwardsStart = snapshot.presentation_end_samples - 16'000;
    for (uint32_t index = 0u; index < backwardsRecovery.count; ++index)
    {
        backwardsRecovery.frames[index] = snapshot;
        backwardsRecovery.frames[index].presentation_end_samples
            = backwardsStart + 1'600 * index;
    }
    backwardsRecovery.latest = backwardsRecovery.frames[backwardsRecovery.count - 1u];
    recoveredSpectrum.setBatch (backwardsRecovery);
    KIRIN_INTERACTION_REQUIRE (
        recoveredSpectrum.presentedEndpointForTest() == backwardsStart);
    KIRIN_INTERACTION_REQUIRE (recoveredSpectrum.focusTrailSizeForTest() == 3u);
    KIRIN_INTERACTION_REQUIRE (recoveredSpectrum.hasFocusLock());
    KIRIN_INTERACTION_REQUIRE (
        std::abs (recoveredSpectrum.focusLockFrequencyHz() - lockedFrequency) < 1.0e-4f);

    uint8_t requestedChannelMode = 0xffu;
    spectrum.onChannelModeChange = [&requestedChannelMode] (uint8_t mode) {
        requestedChannelMode = mode;
        return true;
    };
    const float midX = spectrum_geometry::displayModeBoundsFor (
        1u, outerPlot, scale).getCentreX();
    spectrum.mouseDown (mouseEvent (spectrum, midX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (requestedChannelMode == KIRIN_SPECTRUM_CHANNEL_MID);
    KIRIN_INTERACTION_REQUIRE (
        spectrum.channelModeForTest() == KIRIN_SPECTRUM_CHANNEL_MID);
    KIRIN_INTERACTION_REQUIRE (! spectrum.hasFocusLock() && ! spectrum.hasMark()
                               && spectrum.focusTrailSizeForTest() == 0u);

    SpectrumComponent monoSpectrum;
    monoSpectrum.setSignalActive (true);
    monoSpectrum.setSize (width, height);
    KirinSpectrumView monoSnapshot = snapshot;
    monoSnapshot.channels = 1u;
    monoSpectrum.setSnapshot (monoSnapshot);
    int monoModeCallbacks = 0;
    monoSpectrum.onChannelModeChange = [&monoModeCallbacks] (uint8_t) {
        ++monoModeCallbacks;
        return true;
    };
    const float sideX = spectrum_geometry::displayModeBoundsFor (
        2u, outerPlot, scale).getCentreX();
    monoSpectrum.mouseDown (mouseEvent (monoSpectrum, sideX, controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (monoModeCallbacks == 0);
    KIRIN_INTERACTION_REQUIRE (
        monoSpectrum.channelModeForTest() == KIRIN_SPECTRUM_CHANNEL_LR);
    SpectrumComponent pacedSpectrum;
    pacedSpectrum.setSignalActive (true);
    pacedSpectrum.setSize (width, height);
    pacedSpectrum.setSnapshot (snapshot);
    KirinSpectrumView queuedSnapshot = snapshot;
    queuedSnapshot.presentation_end_samples += 1'600;
    queuedSnapshot.display_db[0] += 6.0f;
    queuedSnapshot.post_dbfs[0] += 6.0f;
    const float heldDelta = pacedSpectrum.readoutDeltaForTest (0u);
    pacedSpectrum.queueSnapshot (queuedSnapshot);
    KIRIN_INTERACTION_REQUIRE (pacedSpectrum.presentedEndpointForTest() == snapshot.presentation_end_samples);
    const double now = juce::Time::getMillisecondCounterHiRes();
    pacedSpectrum.presentationTickAt (now + 50.0);
    KIRIN_INTERACTION_REQUIRE (pacedSpectrum.presentedEndpointForTest() == queuedSnapshot.presentation_end_samples);
    pacedSpectrum.presentationTickAt (now + 90.0);
    KIRIN_INTERACTION_REQUIRE (
        pacedSpectrum.presentedEndpointForTest()
            == queuedSnapshot.presentation_end_samples);
    KIRIN_INTERACTION_REQUIRE (pacedSpectrum.displayedPostForTest (0u)
        < pacedSpectrum.pendingPostForTest (0u));
    KIRIN_INTERACTION_REQUIRE (
        std::abs (pacedSpectrum.readoutDeltaForTest (0u) - heldDelta) < 1.0e-6f);
    KirinSpectrumView fallingSnapshot = queuedSnapshot;
    fallingSnapshot.presentation_end_samples += 1'600;
    fallingSnapshot.post_dbfs[0] -= 20.0f;
    const float releaseStart = pacedSpectrum.displayedPostForTest (0u);
    pacedSpectrum.queueSnapshot (fallingSnapshot);
    pacedSpectrum.presentationTickAt (now + 180.0);
    const float releasedPost = pacedSpectrum.displayedPostForTest (0u);
    KIRIN_INTERACTION_REQUIRE (releasedPost < releaseStart
                               && releasedPost > fallingSnapshot.post_dbfs[0]);
    pacedSpectrum.presentationTickAt (now + 510.0);
    KIRIN_INTERACTION_REQUIRE (
        std::abs (pacedSpectrum.readoutDeltaForTest (0u) - heldDelta) > 0.1f);
    KirinMidSideSpectrumView midSide {};
    midSide.status = KIRIN_SPECTRUM_ACTIVE;
    midSide.has_data = 1u;
    midSide.channels = 2u;
    midSide.sample_rate = snapshot.sample_rate;
    midSide.aperture_samples = snapshot.aperture_samples;
    midSide.fft_size = snapshot.fft_size;
    midSide.approximate_below_hz = snapshot.approximate_below_hz;
    midSide.presentation_end_samples = snapshot.presentation_end_samples;
    midSide.min_hz = snapshot.min_hz;
    midSide.max_hz = snapshot.max_hz;
    for (size_t index = 0u; index < KIRIN_SPECTRUM_BAND_COUNT; ++index)
    {
        midSide.mid_dbfs[index] = -24.0f - 8.0f * std::sin ((float) index * 0.07f);
        midSide.side_dbfs[index] = -62.0f + 7.0f * std::cos ((float) index * 0.11f);
    }
    SpectrumComponent midSideSpectrum;
    midSideSpectrum.setSignalActive (true);
    midSideSpectrum.setSize (width, height);
    midSideSpectrum.setAbsoluteObservation (true);
    midSideSpectrum.setMidSideSnapshot (midSide);
    KIRIN_INTERACTION_REQUIRE (midSideSpectrum.isMidSideObservation());
    KIRIN_INTERACTION_REQUIRE (
        midSideSpectrum.channelModeForTest() == KIRIN_SPECTRUM_SELECTION_MID_SIDE);
    KIRIN_INTERACTION_REQUIRE (midSideSpectrum.absoluteHistorySizeForTest() == 0u);
    KIRIN_INTERACTION_REQUIRE (midSideSpectrum.focusTrailSizeForTest() == 0u);
    KIRIN_INTERACTION_REQUIRE (
        std::abs (midSideSpectrum.readoutMidForTest (120u)
                  - midSide.mid_dbfs[120u]) < 3.0f);
    KIRIN_INTERACTION_REQUIRE (
        std::abs (midSideSpectrum.readoutSideForTest (120u)
                  - midSide.side_dbfs[120u]) < 3.0f);
    juce::Image firstMidSideImage (juce::Image::ARGB, width, height, true);
    { juce::Graphics graphics (firstMidSideImage);
      midSideSpectrum.paintEntireComponent (graphics, true); }
    auto movedSide = midSide;
    movedSide.presentation_end_samples += 1'600;
    for (auto& value : movedSide.side_dbfs) value += 28.0f;
    midSideSpectrum.setMidSideSnapshot (movedSide);
    midSideSpectrum.presentationTickAt (now + 620.0);
    juce::Image movedSideImage (juce::Image::ARGB, width, height, true);
    { juce::Graphics graphics (movedSideImage);
      midSideSpectrum.paintEntireComponent (graphics, true); }
    KIRIN_INTERACTION_REQUIRE (
        countDifferentPixels (firstMidSideImage, movedSideImage) > width / 2);
    SpectrumComponent deltaSelection;
    deltaSelection.setSignalActive (true);
    deltaSelection.setSize (width, height);
    deltaSelection.setAbsoluteObservation (false);
    deltaSelection.setSnapshot (snapshot);
    int deltaMidSideCallbacks = 0;
    deltaSelection.onChannelModeChange = [&deltaMidSideCallbacks] (uint8_t) {
        ++deltaMidSideCallbacks;
        return true;
    };
    const auto midSideButton = spectrum_geometry::displayModeBoundsFor (3u, outerPlot, scale);
    deltaSelection.mouseMove (mouseEvent (
        deltaSelection, midSideButton.getCentreX(), controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (deltaSelection.getTooltip()
        == analysis_ui::midSideModeTooltip (false, true));
    deltaSelection.mouseDown (mouseEvent (
        deltaSelection, midSideButton.getCentreX(), controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (deltaMidSideCallbacks == 0);
    KIRIN_INTERACTION_REQUIRE (
        deltaSelection.channelModeForTest() == KIRIN_SPECTRUM_CHANNEL_LR);
    monoSpectrum.setAbsoluteObservation (true);
    monoSpectrum.mouseMove (mouseEvent (
        monoSpectrum, midSideButton.getCentreX(), controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (monoSpectrum.getTooltip()
        == analysis_ui::midSideModeTooltip (true, false));
    monoSpectrum.mouseDown (mouseEvent (
        monoSpectrum, midSideButton.getCentreX(), controlY, eventTime));
    KIRIN_INTERACTION_REQUIRE (monoModeCallbacks == 0);
}
}
