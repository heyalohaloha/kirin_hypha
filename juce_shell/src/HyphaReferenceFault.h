#pragma once
#include "HyphaReferenceStallNotice.h"
#include "HyphaReferenceStatusModel.h"
#include "HyphaReferenceRuntimeView.h"
#include "HyphaFaultTriggers.h"

namespace hypha::fault
{
inline Id referenceFailure (const reference_ui::State& view)
{
    using namespace reference_ui;
    // The page of A says nothing about a C nobody asked for, so no code may stand alone under it.
    if (view.separateComparisons && view.comparisonSlot == 2 && ! view.checkGuideRequested && ! view.bSelected
        && view.audibleComparisonSlot == 0 && (view.pendingAudition.slot == 2
            || view.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::none)) return Id::none;
    // The runtime's own line counts only while the page shows it: a page that says "preparing" has no failure yet.
    if (view.status.isNotEmpty() && referenceStatusLine (view).text.contains (view.status))
        if (const auto id = fromNotice (view.status); id != Id::none) return id;
    const auto slot = view.pendingAudition.waiting() ? view.pendingAudition.slot : view.comparisonSlot;
    if (slot < 1 || slot > 3) return Id::none;
    if (slot == 3)
    {
        if (view.targetsEnabled && ! view.targets.measuring)
        {
            const auto issue = view.targets.issue.fromLastOccurrenceOf (" / ", false, false);
            if (issue == "MEASUREMENT UNAVAILABLE") return Id::source; // a start failure has its own words, no code
            if (issue == "The file ends early. Export it again." || issue == "FILE UNREADABLE"
                || issue == "AUDIO INVALID") return Id::source;
        }
        if (view.publicationIssue.isNotEmpty())
        {
            const auto id = fromNotice (view.publicationIssue);
            return id == Id::none ? Id::library : id;
        }
        // Some sets were read and are usable: the list is incomplete, not unloaded.
        if (view.songSetsIssue.isNotEmpty()) return view.songSets.empty() ? Id::schema : Id::library;
    }
    if (slot == view.comparisonSlot && preparationFailed (view.rolePreparation)) return Id::source;
    if (view.preparationOverdue.isNotEmpty())
        if (const auto id = fromNotice (stallNotice (view, slot).why); id != Id::none) return id;
    using Step = SourceStep;
    switch (stallStep (view, slot))
    {
        case Step::sourceUnopenable: case Step::sourceDecodeFailed: case Step::sourceUnavailable: return Id::source;
        case Step::cacheSpaceUnavailable: case Step::cacheWriteFailed: return Id::cache;
        case Step::sourceChanged: case Step::sourceFormatChanged:
        case Step::sourceRecordMismatch: case Step::publicationInvalid: return Id::recordMismatch;
        case Step::sourceRecordUnsupported: case Step::setsNotRead: return Id::schema;
        case Step::ready: case Step::playDaw:
            if (slot == 2 && view.comparisonSlot == slot && ! view.kirinOsRequest
                && view.cueSubstitute == CueSubstitute::lengthDiffers)
                return Id::recordMismatch;
            return Id::none;
        case Step::attention:
        {
            const auto& reason = slot == 1 ? view.versionRejectionCode
                               : slot == 3 ? view.referenceRejectionCode : view.checkRejectionCode;
            if (runtime_view::formatUnreadableCode (reason)) return Id::schema;
            if (reason == "reference_source_read_failed" || reason == "reference_source_revalidating")
                return Id::none;
            if (reason == "reference_reattach_choose_source") return Id::none;
            if (reason == "reference_source_unavailable") return Id::source;
            if (reason.startsWith ("reference_library_") || reason.startsWith ("reference_manifest_"))
                return Id::recordMismatch;
            return Id::unknownSource;
        }
        default: return Id::none;
    }
}
}
