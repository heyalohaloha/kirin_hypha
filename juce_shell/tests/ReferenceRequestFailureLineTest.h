#pragma once

#include "ReferenceGuideContractTest.h"
#include "../src/HyphaReferenceStatusModel.h"
#include "../src/HyphaReferenceRuntimeView.h"
#include "../src/HyphaReferenceRuntimeStatus.h"

namespace hypha::tests
{
// 依頼の失敗は、待ちの表示に隠れず状態の行に残る。
template <typename Model>
void verifyKirinOsRequestFailureStaysVisible (const Model& overdue)
{
    using namespace reference_guide_contract;
    for (const bool preset : { false, true })
    for (const auto* failure : { "timed_out", "storage_unavailable", "publication_failed" })
    {
        reference_audition::Snapshot runtime;
        if (preset) runtime.presetSelectionStatus = failure;
        else runtime.candidatePreparationStatus = failure;
        const auto request = reference_ui::runtimeStatus (runtime, overdue);
        auto failed = overdue;
        failed.kirinOsRequest = request.request; failed.status = request.status; failed.action = request.action;
        require (request.action.kind == (preset ? reference_ui::ActionKind::retryPresetPreparation
                                                : reference_ui::ActionKind::retryCandidatePreparation)
                     && reference_ui::referenceStatusLine (failed).text == request.status,
                 "Kirin OS request failure remains visible instead of overdue checking");
        failed.pendingAudition.slot = 1;
        failed.pendingAudition.stage = reference_audition::PendingAuditionView::Stage::checking;
        require (reference_ui::referenceStatusLine (failed).text == request.status,
                 "Kirin OS request failure remains visible while an audition waits");
    }
}
}
