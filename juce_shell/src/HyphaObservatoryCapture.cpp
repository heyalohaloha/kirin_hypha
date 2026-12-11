#include "HyphaObservatoryView.h"

namespace hypha::observatory
{
namespace
{
SizePreset capturePreset (int pixelWidth, int pixelHeight)
{
    const int width = juce::jmax (
        1, juce::roundToInt ((float) pixelWidth / captureRenderScale));
    const int height = juce::jmax (
        1, juce::roundToInt ((float) pixelHeight / captureRenderScale));
    return { width, height, densityForWidth (width), "CAPTURE" };
}

juce::Rectangle<int> scaled (Rect rect)
{
    return {
        juce::roundToInt ((float) rect.x * captureRenderScale),
        juce::roundToInt ((float) rect.y * captureRenderScale),
        juce::roundToInt ((float) rect.width * captureRenderScale),
        juce::roundToInt ((float) rect.height * captureRenderScale),
    };
}
}

juce::Image View::createCaptureImage (int pixelWidth, int pixelHeight,
                                      bool includeGuide,
                                      juce::String capturedAt,
                                      juce::String productVersion,
                                      capture::DisplayMetadata metadata,
                                      const std::vector<KirinMeterHistoryEntry>* historySnapshot) const
{
    const auto preset = capturePreset (pixelWidth, pixelHeight);
    View frame (role);
    frame.selectedDomain = selectedDomain;
    frame.selectedTarget = selectedTarget;
    frame.timeRange = timeRange;
    frame.analysisPage = analysisPage;
    frame.attackPaired = attackPaired;
    frame.selectedMeterContext = selectedMeterContext;
    frame.selectedScaleMode = selectedScaleMode;
    frame.externalAnalysisBodyActive = externalAnalysisBodyActive;
    frame.showRunSummary = showRunSummary;
    frame.runSummary = runSummary;
    frame.observatoryFrame = observatoryFrame;
    frame.frameAvailable = frameAvailable;
    if (selectedDomain == Domain::space)
        frame.monoSumHistory = monoSumHistory;  // Freeze only the measured history, never the live display driver.
    frame.timePresentation = timePresentation;
    frame.sessionCoverage = sessionCoverage;
    frame.haveSessionCoverage = haveSessionCoverage;
    frame.recordDisplay = recordDisplay;
    frame.recordDisplayAvailable = recordDisplayAvailable;
    frame.watchDisplay = watchDisplay;
    frame.watchDisplayAvailable = watchDisplayAvailable;
    frame.chainSnapshot = chainSnapshot;
    frame.chainPoints = chainPoints;
    frame.chainSnapshotAvailable = chainSnapshotAvailable;
    frame.selectedShortTermLoudness = selectedShortTermLoudness;
    frame.setVuCalibration (vuCalibration(), false); // freeze the adopted value, no preference read
    frame.compactShowsMaximum = compactShowsMaximum;
    frame.connectionText = connectionText;
    frame.connectionColour = connectionColour;
    frame.connectionState = connectionState;
    if (includeGuide)
    {
        frame.guidePrimary = guidePrimary;
        frame.guideDetail = guideDetail;
        frame.guideEmphasized = guideEmphasized;
    }
    if (levelInspection.held() && selectedDomain == Domain::level)
    {
        frame.levelInspection = levelInspection;
        frame.sessionCoverage = levelInspection.sessionCoverage;
        frame.haveSessionCoverage = levelInspection.haveSessionCoverage;
        frame.history = levelInspection.snapshot;
        // Match the held evidence, including anything that was absent then.
        // A later live meter or chain must not fill gaps in a frozen chart.
        frame.frameAvailable = levelInspection.packetFrameAvailable;
        frame.observatoryFrame = frame.frameAvailable ? levelInspection.packetFrame : KirinObservatoryFrame {};
        // Watch has no pinned receipt here; the latest PSR/CREST must not cross the HOLD boundary.
        frame.watchDisplay = {};
        frame.watchDisplayAvailable = false;
        frame.chainSnapshotAvailable = levelInspection.chainSnapshot.count > 0u;
        frame.chainSnapshot = levelInspection.chainSnapshot;
        frame.chainPoints = levelInspection.chainPoints;
    }
    else
        frame.history = historySnapshot != nullptr ? *historySnapshot : history;
    frame.captureFrame = true;
    frame.jungleAppearance = jungleAppearance;
    frame.presentationOutput = presentation::OutputTarget::capture;
    frame.captureTimestamp = capturedAt.isNotEmpty()
        ? std::move (capturedAt)
        : juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S");
    frame.captureVersion = std::move (productVersion);
    frame.captureMetadata = metadata.normalized();
    frame.onCapture = [] {};
    frame.updateControls();
    frame.setSize (preset.width, preset.height);

    juce::Image image (juce::Image::RGB, pixelWidth, pixelHeight, false);
    juce::Graphics graphics (image);
    graphics.addTransform (juce::AffineTransform::scale (captureRenderScale));
    frame.paintEntireComponent (graphics, true);
    return image;
}

juce::Rectangle<int> View::captureBodyBounds (int pixelWidth, int pixelHeight,
                                              bool includeGuide) const
{
    const auto preset = capturePreset (pixelWidth, pixelHeight);
    const auto presence = includeGuide && guidePresence() == GuidePresence::present
        ? GuidePresence::present : GuidePresence::absent;
    return scaled (shellLayout (role, preset, presence).body);
}
}
