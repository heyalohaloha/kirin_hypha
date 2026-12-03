#pragma once
#include "../src/reference_audition/ReferenceComparisonController.h"

inline hypha::reference_audition::ReferenceStartIntent::Press blindPress (
    const hypha::reference_audition::Snapshot& snapshot)
{
    const auto& v = snapshot.versionSelection ? *snapshot.versionSelection : snapshot;
    return { { snapshot.referenceEditorEpoch, v.selectionGeneration, snapshot.referenceRestoreEpoch,
               snapshot.referenceSafetyEpoch, snapshot.offlineRenderEpoch },
             snapshot.aWindowTarget.epoch, snapshot.pendingAudition.intentId,
             { v.blindCalibrationGeneration, v.blindRequiredAAttenuationDb } };
}
