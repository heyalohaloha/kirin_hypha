#pragma once
#include "HyphaObservationEquality.h"
#include "HyphaSessionPresentation.h"
#include "HyphaObservatoryContract.h"
#include "HyphaAnalysisNavigation.h"
#include "kirin_hypha_level_snapshot.h"
#include "kirin_hypha_w5.h"
#include "kirin_hypha_navigation_snapshot_ffi.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <functional>
#include <vector>
#include <tuple>
#include <utility>

// External UI, settings and processor ports for the complete shipping methods.
// No Watch assignment, publication decision, or display equality is copied here.
namespace juce {
struct Time { inline static double nowMs = 0; static double getMillisecondCounterHiRes() { return nowMs; } };
struct String { bool isNotEmpty() const { return false; } };
template <typename T> T jlimit(T low, T high, T value) { return std::max(low, std::min(high, value)); }
template <typename T> T jmin(T a, T b) { return std::min(a, b); }
}
namespace hypha::meter_context { inline bool drumAttackAvailable(int) { return true; } }
namespace hypha::comparison_presentation { inline juce::String spectrumStatusText(int, int) { return {}; } }
using Domain = hypha::observatory::Domain;
using Target = hypha::observatory::ObservationTarget;
namespace observation_equality = hypha::observation_equality;
namespace session_presentation = hypha::session_presentation;
struct Bounds { int getWidth() const { return 300; } bool operator!=(const Bounds&) const { return false; } };
struct View {
    KirinWatchDisplay watchDisplay {}; bool watchDisplayAvailable = false;
    Domain selectedDomain = Domain::level; Target selectedTarget = Target::absolute;
    int bodyArea = 0, paints = 0;
    struct { bool takeDue(double) const { return false; } } levelReadout, vuNumericReadout; // paint-side ports; no paint runs here
    double numericInterval = -1;
    hypha::session_presentation::Gate sessionPresentation;
    KirinMeterSessionV2 sessionCoverage {}; bool haveSessionCoverage = false;
    KirinObservatoryFrame observatoryFrame {}; bool frameAvailable = false;
    std::function<bool()> onStoppedMaximumHost; bool lastStoppedMaximumHostForPaint = false;
    void refreshStoppedMaximumHost();
    void invalidateSessionPresentation();
    bool retainSessionPoll(const KirinObservatoryFrame*,const KirinMeterSessionV2*,unsigned,bool,double);
    void setLevelNumericInterval(double ms) { numericInterval = ms; }
    void repaint(int) { ++paints; }
    void repaint() { ++paints; }
    bool setWatchDisplay(const KirinWatchDisplay&, bool);
    void setSurroundMeasurementOnly(bool) {} void setMeasurementFormatHeld(bool, bool = true) {}
    bool candidateIsolated = false;
    bool sessionBusyForCapture = false; // HyphaSessionCoverage の retainSessionPoll が書く
    void setCandidateMeasurementIsolated(bool value) { candidateIsolated = value; }
    bool measureLiveSelected() const { return false; } // MEASURE AUTO/SOUND (B-10926) is not under test here
    bool setHybridVuOnRecordEnabled(bool) { return false; } bool setHostRecording(bool) { return false; }
    void setVuCalibration(int, bool) {} bool hybridVuVisible() const { return false; } void toFront(bool) {}
    bool isReferenceOwned() const { return false; } void setReferenceOwned(bool) {}
    Target target() const { return selectedTarget; } Target preferredTarget() const { return selectedTarget; }
    int vuCalibration() const { return 0; } bool compactMaximum() const { return false; } bool sessionSummaryPending() const { return false; }
    void setTarget(Target value) { selectedTarget = value; }
    hypha::observatory::TimeRange selectedTimeRange() const { return hypha::observatory::TimeRange::seconds30; }
    void setTimeRange(hypha::observatory::TimeRange) {} struct LevelSplit { void setPosition(int) {} } levelSplit;
    int meterContext() const { return 0; } void setMeterContext(int) {}
    int scaleMode() const { return 0; } void setScaleMode(int) {}
    KirinObservatoryFrame frameForPoll() const { return {}; }
    bool fullCockpit() const { return false; } Bounds bodyBounds() const { return {}; }
    uint64_t levelChainRevision(bool) const { return 0; }
    template <typename... T> void setLevelObservation(T&&...) {}
    bool w5LevelVisible() const { return true; }
    // B-10838: a retained packet keeps its original deadline; only expiry clears it (as View::expireW5Level).
    void expireW5Level() { if (w5Available && juce::Time::getMillisecondCounterHiRes() >= w5Expires) w5Available = false; }
    void setW5Level(const KirinObservatoryFrame&, const KirinW5LevelDelta* value)
    {
        w5Available = value != nullptr;
        if (value) w5Expires = juce::Time::getMillisecondCounterHiRes() + value->remaining_ms;
    }
    bool w5Available = false; double w5Expires = 0;
    void setObservatoryFrame(const KirinObservatoryFrame&, bool) {} void clearChainObservation() {}
    void setShortTermLoudness(bool) {} void setSessionCoverage(const KirinMeterSessionV2&);
    struct Capabilities { bool historyRange = false; }; Capabilities capabilities() const { return {}; }
    void setHistory(std::vector<KirinMeterHistoryEntry>) {} void setConnection(int, int, int) {} void clearGuide() {}
};
struct Processor {
    struct DisplayOptions { double ms = 200; double numericMs() const { return ms; } };
    struct DisplayPreference { DisplayOptions options; DisplayOptions get() const { return options; } } displaySettings;
    KirinWatchDisplay next {}; bool available = false, levelReady = false;
    bool isolation = false;
    bool candidateMeasurementIsolated() const { return isolation; }
    Target preferredTarget = Target::absolute;
    KirinObservatoryFrame frame {};
    KirinMeterSessionV2 coverage {}; unsigned coverageStatus = KIRIN_SNAPSHOT_BUSY;
    bool pollW5LevelDelta(const KirinObservatoryFrame&, KirinW5LevelDelta& value) { value.remaining_ms = 1000; return true; }
    void stageWatchTimePair(uint64_t, bool, const KirinObservatoryFrame*) noexcept {}
    void stageWatchMeterDetail(uint64_t, const KirinMeterSession*, int, bool, bool) noexcept {}
    bool pollWatchDisplay(KirinWatchDisplay& value) { value = next; return available; }
    template <typename... T> bool pollLevelSnapshot(KirinLevelSnapshot& value,T&&...) { value.frame = frame; return levelReady; }
    bool pollObservatoryFrame(KirinObservatoryFrame& value) { value = frame; return true; }
    bool surroundMeasurementOnly() const { return false; } bool measurementFormatHeld() const { return false; } bool isRecording() const { return false; }
    uint64_t hostProcessHeartbeatValue() const { return 0; } bool isHostRecording() const { return false; }
    bool hybridVuOnRecordPreference() const { return false; } int refreshHybridVuCalibration() { return 0; }
    juce::String hybridVuCalibrationScope() const { return {}; }
    bool stereoWorkflowsSupported() const { return true; } bool licenseIsOs() const { return false; }
    Domain preferredDomain = Domain::level;
    uint8_t observatoryDomainPreference() const { return hypha::observatory::stateValue(preferredDomain); }
    hypha::analysis_navigation::Page preferredTimePage = hypha::analysis_navigation::Page::meters;
    hypha::analysis_navigation::Page timePagePreference() const noexcept { return preferredTimePage; }
    uint32_t legacyTimeSerial = 0;
    uint32_t legacyTimeRestoreSerial() const noexcept { return legacyTimeSerial; }
    uint8_t observatoryTargetPreference() const { return hypha::observatory::stateValue(preferredTarget); }
    int observatoryTimeRangePreference() const { return 0; } int levelSplitPreference() const { return 667; } int meterContextPreference() const { return 0; }
    int scaleModePreference() const { return 0; } int spectrumSizePreference() const { return 0; }
    uint32_t editorSizePreference = 0;
    uint32_t observatoryEditorSizePreference() const { return editorSizePreference; } bool useShortTermLoudness() const { return false; }
    int pairState = 0;
    int pairStatus() const { return pairState; } juce::String pairDisplayName() const { return {}; }
    juce::String preName() const { return {}; }
    template <typename... T> bool pollMeterDeltaHistory(T&&...) { return false; }
    bool localBlindProductSupported() const { return true; }
};
// The PRE badge's name is not part of this packet contract: the fake never connects one.
namespace hypha::pair_labels { template <class Cache, class Processor> juce::String connectedBadge (Cache&, Processor&, double) { return {}; } }
namespace hypha::snapshots {
struct Source { Processor& processor; explicit Source(Processor& p):processor(p) {}
 uint32_t session(KirinMeterSessionV2& value) { value = processor.coverage; return processor.coverageStatus; } };
}
inline int observatoryPairText(bool, int, juce::String) { return 0; }
inline int observatoryPairColour(bool, int) { return 0; }
inline int observatoryConnectionState(bool, int) { return 0; }
struct SpectrumView { void setAbsoluteObservation(bool) {} void setComparisonStatus(juce::String) {} };
struct KirinHyphaEditor {
    int badgeNames = 0;
    Processor processorRef; View observatoryView; SpectrumView spectrumView;
    KirinWatchDisplay observatoryWatchDisplay {}; bool haveObservatoryWatchDisplay = false;
    Domain observatoryDomain = Domain::level; bool isPost = !KIRIN_HYPHA_PRE_DISPLAY;
    bool localBlindOpen = false, liveBlindOpen = false;
    uint64_t watchWindowId = 0; bool informationBlockedByBlind() const { return false; }
    uint32_t seenLegacyTimeRestore = 0;
    bool watchRestoredView = false; uint8_t watchUserTimeRange = 255; void publishUserWatchView() {}
    struct { std::optional<int> base; bool ownsLocalTime = false; } watchTransient;  // No remote view request is shown here.
    double localBlindPresentationAt = 0, observedHostProcessHeartbeatAt = 0;
    uint64_t observedHostProcessHeartbeat = 0; size_t observatorySizeIndex = 0;
    using AnalysisPage = hypha::analysis_navigation::Page; AnalysisPage analysisPage = AnalysisPage::meters;
    std::array<KirinChainPoint, KIRIN_CHAIN_CAPACITY> chainPoints {};
    struct Constrainer { hypha::observatory::EditorSize allowedSize(hypha::observatory::EditorSize value) { return value; } } sizeConstrainer;
    void refreshWatchSnapshot(); void refreshObservatory();
    void refreshLocalBlindProduct() {} void syncAnalysisDemand() {} void refreshLiveBlind() {}
    void setObservatoryDomain(Domain value) { observatoryDomain = value; observatoryView.selectedDomain = value; }
    double nowSecs() const { return 1; } void resized() {} void configureSpectrumAnalysis() {}
    void setAnalysisPage(AnalysisPage value) { analysisPage = value; } void updateTimePageNavigation() {}
    void leaveDrumOutsideTrack() {}
    hypha::observatory::EditorSize editorSizeWritten {}, editorSize { 300, 200 };
    std::uint32_t editorSizeStoredStamp = 0;
    bool referenceSizeHeld = false;
    bool referenceHoldsEditorSize() const { return referenceSizeHeld; }
    void updateResizeLimits() {} int getWidth() const { return editorSize.width; } int getHeight() const { return editorSize.height; }
    void setSize(int width, int height) { editorSize = { width, height }; }
    void applyObservedEditorSize(std::uint32_t stamp, hypha::observatory::EditorSize size) {
        editorSizeStoredStamp = stamp; editorSizeWritten = size; setSize(size.width, size.height);
    }
    void refreshComparisonNotice(const KirinObservatoryFrame&) {}
    int observedReferencePairState = -1;
    void refreshReferenceAudition(const KirinObservatoryFrame&, bool, int pairState) { observedReferencePairState = pairState; }
    void refreshTimeSnapshot() {}
    std::uint64_t measureFileRequest {}; void refreshMeasureSound(const KirinObservatoryFrame*, int) {}
    void refreshMissingPairRepair(const KirinObservatoryFrame*) {}
};

namespace hypha::observatory { using View = ::View; }
using KirinHyphaProcessorBase = Processor;
