#pragma once
#include "LevelSplitContract.h"
#include "NameSelectAllContract.h"
#include "FooterShortNoticeBoundaryContract.h"
#include "ReadabilityFixesContract.h"
#include "RoleTitleBoundsContract.h"
#include "FreqFrameDeliveryTest.h"
#include "VisualReadabilityContract.h"
#include "SpectrumProductCadenceTest.h"
#include "SpectrumSettingsQa.h"
#include "ReferenceLibraryFormatUiTest.h"
#include "ReferenceMonoVisualTest.h"

#include "ObservationPageContractTest.h"
#include "LanguageContract.h"
#include "ObservatoryCompositeContractTest.h"
#include "PerceptualHistoryContractTest.h"
#include "TimePageNavigationContractTest.h"
#include "MenuArrowContract.h"
#include "SpectrumFocusTrailContractTest.h"
#include "SpectrumPresentationContractTest.h"
#include "RunSummaryContractTest.h"
#include "GuideFrequencyOverlayContractTest.h"
#include "AbsoluteTimelineContractTest.h"
#include "AbsoluteSpectrumContractTest.h"
#include "ObservatoryViewContractTest.h"
#include "LuNeedleContractTest.h"
#include "BlindLongNameResultTest.h"
#include "CaptureHistoryContractTest.h"
#include "ComparisonPresentationContractTest.h"
#include "TimeFieldContractTest.h"
#include "TimeHistoryContractTest.h"
#include "SpaceFieldContractTest.h"
#include "ReferenceAuditionComponentContractTest.h"
#include "ReferenceCompactCapacityContract.h"
#include "OsAccessUiContractTest.h"
#include "HyphaInformationContractTest.h"
#include "ChainTimingTextContract.h"
#include "HybridVuContractTest.h"
#include "MeterMaterialPreferenceContract.h"
#include "LocalBlindUiContractTest.h"
#include "LocalBlindNamedUiContractTest.h"
#include "LiveBlindUiContractTest.h"
#include "VersionBlindScreenContractTest.h"
#include "MeasureBackupDialogContract.h"
#include "NoteDialogContract.h"
#include "ReferenceReachabilityContract.h"
#include "BlindLightContract.h"
#include "LiveCompareFooterContractTest.h"
#include "ReferenceAccessPanelContractTest.h"
#include "ObservationEqualityContractTest.h"
#include "PolylineGeometryContractTest.h"
#include "SpectrumPerformanceFixture.h"
#include "SpectrumPaintCostTest.h"
#include "SpectrumPathReuseTest.h"
#include "FreqRichDisplayContract.h"
#include "SpectrumResponsiveGeometryContractTest.h"
#include "TypographyContractTest.h"
#include "AnalysisDemandContractTest.h"
#include "PreparedFormatContractTest.h"
#include "MeasurementSpanContractTest.h"
#include "AlwaysVisibleContractTest.h"
#include "MaterialCacheContract.h"
#include "StoppedHistoryContract.h"
#include "ShellRepairUiContract.h"
#include "SpectrumLowScopeContract.h"
#include "DeltaWeakBandsContract.h"
#include "SoundHeadlineContract.h"
#include "StoppedTailContract.h"
#include "ClipCountLayoutContract.h"
#include "LevelStoppedStateContract.h"

namespace hypha::tests
{
inline bool verifyUiFeatureContracts (int argc, char** argv)
{
    checkClipCountLayout (visual_readability::require);
    checkLevelStoppedStates (visual_readability::require);
    if (argc == 2 && std::string_view (argv[1]) == "--feedback-link-only")
    {
        verifyFeedbackLinkContract ([] (bool ok, const char* message)
        {
            if (! ok) { std::cerr << "Feedback Link: " << message << '\n'; std::exit (1); }
        });
        return true;
    }
    if (argc == 2 && std::string_view (argv[1]) == "--footer-short-notice-only")
    { verifyFooterShortNoticeBoundary(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--name-select-all-only")
    { verifyNameSelectAll(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--bounce-notices-only")
    { verifyAllListenText (visual_readability::require); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--readability-fixes-only")
    { readability_fixes::verify(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--visual-readability-only")
    { visual_readability::verify(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--role-title-only")
    { role_title_bounds::verify(); return true; }
    if (argc >= 2 && std::string_view(argv[1]) == "--freq-settings-qa")
    { std::exit(settings_qa::main(argc, argv)); }
    if (argc == 2 && std::string_view (argv[1]) == "--low-playback-only")
    { verifyLowPlaybackLoad(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--freq-vblank-only")
    { verifyFreqVBlankInteractive(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--vu-vblank-only")
    { verifyVuVBlankInteractive(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--vu-animation-only")
    { verifyVuAnimatorLifecycle(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--vu-performance-only")
    { measureVuFramePerformance(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--blind-long-name-only")
    { verifyBlindLongNameResult ([] (bool ok, const char* message) { if (!ok) throw std::runtime_error (message); }, juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_UI_REFINEMENT_DIR", {})); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--lu-needle-only")
    { verifyLuNeedleContract(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--vu-layer-only")
    { verifyVuLayerParity(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--vu-frame-trace-only")
    { verifyVuFrameTrace(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--freq-product-cadence-only")
    { verifySpectrumProductCadence(); verifySpectrumProductGlowLayers(); verifySpectrumImmediateInteraction(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--freq-path-reuse-only")
    { verifySpectrumPathReuse(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--freq-paint-cost-only")
    { measureSpectrumPaintCost(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--freq-rich-only")
    { verifyFreqRichDisplayContract(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--language-only")
    { verifyLanguageContract(); return true; }
    if (argc == 1 || (argc == 2 && std::string_view (argv[1]) == "--reference-format-only"))
        verifyReferenceLibraryFormatStatus();
    if (argc == 2 && std::string_view (argv[1]) == "--reference-format-only") return true;
    if (argc == 2 && std::string_view (argv[1]) == "--reference-mono-only")
    { verifyMonoVersionVisual(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--absolute-analysis-help-only")
    {
        verifyAbsoluteAnalysisHelp();
        language_contract::verifyCatalog();
        language_contract::verifyWidths();
        verifyAbsoluteTimelineContract();
        verifyPerceptualHistoryContract();
        return true;
    }
    const bool repairsOnly = argc == 2 && std::string_view (argv[1]) == "--shell-repairs-only";
    if (repairsOnly) { shell_repairs::verify(); return true; }
    for (int bpm : { 0, 120, 123 })
        if (argc == 2 && std::string (argv[1]) == "--warming-laps-" + std::to_string (bpm))
        { replay_after_stop::verifyWarmingLaps (bpm); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--stopped-history-only") { verifyStoppedHistoryContract(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--stopped-tail-only") { stopped_tail::verify(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--sound-headline-only") { sound_headline::verify(); return true; }
    if (argc == 2 && std::string_view (argv[1]) == "--delta-weak-bands-only") { delta_weak_bands::verify(); return true; }
    const bool entryOnly = argc == 2 && std::string_view (argv[1]) == "--product-entry-only";
    const bool updatesOnly = argc == 2 && std::string_view (argv[1]) == "--observation-update-only";
    const bool focusOnly = argc == 2 && std::string_view (argv[1]) == "--spectrum-focus-only";
    const bool hybridVuOnly = argc == 2 && std::string_view (argv[1]) == "--hybrid-vu-only";
    const bool typographyOnly = argc == 2 && std::string_view (argv[1]) == "--typography-only";
    const bool typographyVisualOnly = argc == 2
        && std::string_view (argv[1]) == "--typography-visual-only";
    const bool timeHistoryOnly = argc == 2
        && std::string_view (argv[1]) == "--time-history-only";
    const bool analysisDemandOnly = argc == 2
        && std::string_view (argv[1]) == "--analysis-demand-only";
    const bool absoluteSpectrumOnly = argc == 2
        && std::string_view (argv[1]) == "--absolute-spectrum-only";
    const bool spaceOnly = argc == 2 && std::string_view (argv[1]) == "--space-only";
    if (argc != 1 && ! entryOnly && ! updatesOnly && ! focusOnly && ! hybridVuOnly
        && ! typographyOnly && ! typographyVisualOnly && ! timeHistoryOnly
        && ! analysisDemandOnly && ! absoluteSpectrumOnly && ! spaceOnly)
    {
        std::cerr << "Usage: KirinUiRenderContractTests [--reference-format-only|--reference-mono-only|--shell-repairs-only|"
                     "--absolute-analysis-help-only|--product-entry-only|"
                     "--observation-update-only|--spectrum-focus-only|--hybrid-vu-only|"
                     "--typography-only|--typography-visual-only|--time-history-only|"
                     "--analysis-demand-only|--absolute-spectrum-only|--space-only]\n";
        std::exit (EXIT_FAILURE);
    }
    prepared_format_contract::verify();
    measurement_span_contract::verify();
    observation_equality_contract::verify();
    always_visible::verify();
    comparison_presentation_contract::verify();
    analysis_demand_contract::verify();
    // The row rule FREQ and SPACE share. Cheap, so every focused run exercises it.
    verifyTimeFieldContract();
    if (analysisDemandOnly) return true;
    if (spaceOnly)
    {
        verifySpaceFieldContract();
        return true;
    }
    if (absoluteSpectrumOnly)
    {
        verifyAbsoluteSpectrumContract();
        return true;
    }
    verifyPolylineGeometryContract();
    verifySpectrumResponsiveGeometry();
    if (updatesOnly) return true;
    if (timeHistoryOnly)
    {
        verifyTimeHistoryContract();
        return true;
    }
    role_title_bounds::verify();
    verifyTypographyContract();
    if (typographyOnly) return true;
    if (typographyVisualOnly)
    {
        verifyObservatoryViewContract();
        verifyObservatoryCompositeContract();
        return true;
    }
    if (hybridVuOnly)
    {
        verifyHybridVuContract();
        verifyMeterMaterialPreferenceContract();
        return true;
    }
    if (focusOnly)
    {
        std::cout << std::unitbuf << "Starting focused Spectrum contracts\n";
        verifySpectrumFocusTrailContract();
        verifySpectrumFocusTrailRendering (spectrumPerformanceFixture());
        return true;
    }
    shell_repairs::verify();
    verifyInformationContract();
    verifyChainTimingTextContract();
    verifyChainTimingFooterContract();
    verifyReferenceAccessPanelContract();
    verifyReferenceAuditionComponentContract();
    reference_compact_capacity::verify();
    verifyOsAccessUiContract();
    verifyTimePageNavigationContract();
    verifyMenuArrowContract();
    verifyLocalBlindUiContract();
    verifyLocalBlindNamedUiContract();
    verifyLiveBlindUiContract();
    verifyVersionBlindScreen();
    blind_light_contract::verify();
    if (entryOnly)
    {
        verifyLiveCompareFooterContract();
        std::cout << "Product entry: PASS (82 role/size layouts, 41 Reference layouts, update dispatch, DRUM navigation)\n";
        return true;
    }
    verifyNameSelectAll();
    verifyFooterShortNoticeBoundary();
    verifyNoteDialog();
    verifyMeasureBackupDialog();
    verifyReferenceReachability();
    verifyObservationPageContract();
    verifyObservatoryCompositeContract();
    verifyPerceptualHistoryContract();
    verifySpectrumFocusTrailContract();
    verifySpectrumPresentationContract();
    verifyRunSummaryContract();
    verifyGuideFrequencyOverlayContract();
    verifyAbsoluteTimelineContract();
    verifyMaterialCacheContract();
    verifyStoppedHistoryContract();
    delta_weak_bands::verify();
    sound_headline::verify();
    stopped_tail::verify();
    verifyAbsoluteSpectrumContract();
    verifyPerceptualRenderingContract();
    verifyHybridVuContract();
    verifyMeterMaterialPreferenceContract();
    verifyLuNeedleContract();
    verifyObservatoryViewContract();
    verifyCaptureHistoryContract();
    visual_readability::verify();
    verifyTimeHistoryContract();
    verifySpaceFieldContract();
    return false;
}
}
