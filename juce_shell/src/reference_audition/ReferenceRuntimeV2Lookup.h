#pragma once
#include "ReferenceRuntimeV2Controller.h"

// Workspace の公開から、曲・Check・候補・区間を ID で引く小さな関数（ReferenceRuntimeV2Workspace.cpp から分けた）。
namespace hypha::reference_audition::v2_lookup
{
    inline const RuntimePreset* findPreset (const RuntimeWorkspace& workspace,
                                     const juce::String& id)
    {
        for (const auto& preset : workspace.presets)
            if (preset.sourcePresetArtifact.presetId == id)
                return &preset;
        return nullptr;
    }
    void appendPresetOptions (Snapshot& snapshot, const RuntimeWorkspace& workspace, int trackChannels)
    {
        appendRuntimePresetOptions (snapshot, workspace, trackChannels);
    }
    inline const RuntimeCheck* findCheck (const RuntimePreset& preset, const juce::String& id)
    {
        for (const auto& check : preset.checks)
            if (check.checkId == id)
                return &check;
        return nullptr;
    }
    inline const RuntimeCandidate* findCandidate (const RuntimeCheck& check, const juce::String& id)
    {
        for (const auto& candidate : check.candidates)
            if (candidate.prepared && (id.isEmpty() || candidate.candidateId == id))
                return &candidate;
        return nullptr;
    }
    inline const RuntimeCue* findCue (const RuntimeCandidate& candidate, const juce::String& id)
    {
        for (const auto& cue : candidate.cues)
            if (cue.cueId == id)
                return &cue;
        return nullptr;
    }
    // V は Cue に関わらず曲全体を鳴らす。
    inline RuntimeCue wholeVersionCue (const RuntimeCue& cue, const RuntimeSource& source)
    {
        auto whole = cue;
        whole.startSample = 0;
        whole.endSample = source.audio.totalSampleFrames; // playback identity; effectiveCueEnd bounds audio
        whole.sampleRateHz = source.audio.sampleRateHz;
        whole.loopEnabled = false;
        whole.label = "Full song";
        return whole;
    }
}
