#include "ReferenceAuditionComponentContractTest.h"
#include "ReferenceStallNoticeTest.h"
#include "ReferenceMissingFilePreview.h"
#include "ReferenceStallSnapshots.h"
#include "ReferenceMissingCheckTest.h"
#include "ReferenceGuideContractTest.h"
#include "ReferenceStageTableTest.h"
#include "ReferenceVersionOutsideWaitUiTest.h"
#include "ReferenceTextRepairsTest.h"
#include "ReferenceAWindowTest.h"
#include "ReferenceLowRateTest.h"
#include "ReferenceFollowViewContract.h"
#include "ReferenceMeasuredTargetUiTest.h"
#include "ReferenceOverlayRepairsTest.h"
#include "ReferenceBalanceAlignmentTest.h"
#include "ReferenceCompactBalanceFitTest.h"
#include "ReferenceCompactCheckFitTest.h"
#include "ReferenceVersionCompactTest.h"
#include "ReferenceBPublicationReadoutTest.h"
#include "../src/reference_audition/ReferenceLiveWindowLoudness.cpp"
#include "ValidationStorageSandbox.h"

#include <iostream>

#include <juce_gui_basics/juce_gui_basics.h>

#include "ReferenceSelectionReopenTest.h" // last: it brings in CoreFoundation on macOS

int main (int argc, char** argv)
{
    ValidationStorageSandbox storage;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (argc == 2 && juce::String (argv[1]) == "--change-notes-ui-only")
    { hypha::tests::verifyReferenceChangeNotesUiContract(); return 0; }
    if (argc == 3 && juce::String (argv[1]) == "--reference-text-snapshots")
    { hypha::tests::reference_text_repairs::exportSnapshots (juce::File (argv[2])); return 0; }
    if (argc == 3 && juce::String (argv[1]) == "--balance-alignment-snapshots")
    { hypha::tests::balance_alignment::exportImages (juce::File (argv[2])); return 0; }
    const juce::String mode (argc == 2 ? argv[1] : "");
    if (mode == "--reference-low-rate-only") { hypha::tests::reference_low_rate::verify(); return 0; }
    if (mode == "--reference-version-outside-wait-only") { hypha::tests::verifyVersionOutsideWaitUi(); return 0; }
    if (mode == "--b-publication-readout-only") { hypha::tests::reference_b_publication_readout::verify(); return 0; }
    if (mode == "--balance-alignment-only") { hypha::tests::balance_alignment::verify(); return 0; }
    if (mode == "--unused-overlay-roundtrip-only") { hypha::tests::reference_overlay::verifyUnusedOverlayRoundTrip(); return 0; }
    if (mode == "--listening-check-sizes-only") { hypha::tests::reference_a_window::verifyListeningAtSizes(); return 0; }
    if (mode == "--target-balance-sizes-only") { hypha::tests::reference_overlay::verifyTargetBalanceSizes(); return 0; }
    if (mode == "--compact-balance-fit-only") { hypha::tests::reference_overlay::verifyCompactBalanceFit(); return 0; }
    if (mode == "--compact-check-fit-only") { hypha::tests::reference_compact_check::verify(); return 0; }
    if (mode == "--range-label-only") { hypha::tests::verifyRangeLabelSpacing(); return 0; }
    if (mode == "--reference-follow-only") { hypha::tests::reference_follow_view::verify(); return 0; }
    if (argc == 3 && juce::String (argv[1]) == "--reference-stall-snapshots")
    { hypha::tests::exportReferenceStallSnapshots (juce::File (argv[2])); return 0; }
    if (mode == "--reference-stall-only") { hypha::tests::verifyReferenceStallAndNextStep(); hypha::tests::verifyReferenceMissingFileStatus(); return 0; }
    if (mode == "--reference-guide-only") { hypha::tests::verifyReferenceGuideContract(); return 0; }
    if (mode == "--reference-level-guide-only") { hypha::tests::verifyReferenceLevelGuide(); return 0; }
    if (mode == "--missing-check-navigation-only") { hypha::tests::verifyMissingCheckNavigation(); return 0; }
    if (mode == "--missing-check-text-only") { hypha::tests::verifyMissingCheckText(); return 0; }
    hypha::tests::measured_target_ui::verify (storage.directory());
    if (mode == "--reference-overlay-only")
    { hypha::tests::reference_overlay::verify(); hypha::tests::reference_overlay::verifyRepairs(); return 0; }
    namespace repairs = hypha::tests::reference_text_repairs;
    if (mode == "--reference-approval-only") { repairs::verifyApprovalPreview(); return 0; }
    if (mode == "--reference-v-stop-text-only") { repairs::verifyVersionStopText(); return 0; }
    if (mode == "--reference-c-legend-only") { repairs::verifyLegends (true); return 0; }
    if (mode == "--reference-b-legend-only") { repairs::verifyLegends (false); return 0; }
    if (mode == "--reference-c-match-fit-only") { repairs::verifyCMatchFit(); return 0; }
    if (mode == "--reference-onset-only") { repairs::verifyOnsetMeaning(); return 0; }
    if (mode == "--reference-cue-label-only") { repairs::verifyCueLabels(); return 0; }
    if (mode == "--reference-selection-reopen-only") { hypha::tests::verifyReferenceSelectionReopens(); return 0; }
    if (mode == "--reference-a-window-only") { hypha::tests::reference_a_window::verify(); return 0; }
    // First, while the message queue holds only what start-up posted: this test delivers it.
    hypha::tests::verifyReferenceSelectionReopens();
    hypha::tests::verifyMissingCheckNavigation();
    hypha::tests::verifyMissingCheckText();
    repairs::verifyVersionStopText();
    repairs::verifyApprovalPreview(); repairs::verifyAudibleGainReadout(); repairs::verifyLegends (true); repairs::verifyLegends (false);
    repairs::verifyCMatchFit(); repairs::verifyOnsetMeaning(); repairs::verifyCueLabels();
    repairs::verifyCLimitNoticeFits();
    hypha::tests::reference_a_window::verify();
    hypha::tests::reference_low_rate::verify();
    hypha::tests::balance_alignment::verify();
    hypha::tests::reference_overlay::verify();
    hypha::tests::reference_overlay::verifyRepairs();
    hypha::tests::reference_overlay::verifyCompactBalanceFit();
    hypha::tests::reference_compact_check::verify();
    hypha::tests::verifyReferenceAuditionComponentContract();
    std::cout << "Reference audition component contract tests passed\n";
    return 0;
}
