#pragma once

static void testMissingWholeSongVersionLevel (const juce::File& sandbox)
{
    namespace control = hypha::tests::reference_control;
    for (bool summaryExists : { false, true })
    {
        const auto root = sandbox.getChildFile (summaryExists ? "without-peak" : "without-summary");
        require (root.createDirectory(), "unmeasured Version fixture directory");
        const auto file = root.getChildFile ("source.wav");
        const auto recording = "22222222-2222-4222-8222-222222222222";
        const auto version = "33333333-3333-4333-8333-333333333333";
        auto fixture = makeWholeSongFixture (root, file, recording, version);
        const auto measurement = fixture.source["measurement"];
        if (summaryExists)
            measurement["summary"].getDynamicObject()->setProperty ("max_true_peak_dbtp", juce::var());
        else
            measurement.getDynamicObject()->setProperty ("summary", juce::var());
        fixture.receipt = stageWholeSongArtifact (root, "sources", fixture.source);
        auto preset = bindRuntimeV2WorkVersionPresetToSource (
            "88888888-8888-4888-8888-888888888888", "99999999-9999-4999-8999-999999999999",
            fixture.receipt, juce::SHA256 (file).toHexString(), fixture.pcmHash, recording,
            version, fixture.audio.getNumSamples());
        auto* obj = preset.getDynamicObject();
        obj->setProperty ("format", "kirin_hypha_reference_library_preset");
        obj->setProperty ("version", "1.0");
        obj->removeProperty ("work_id");
        obj->removeProperty ("source_preset_artifact");
        preset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
        require (writeJson (root.getChildFile ("library/manifest.json"), independentLibraryManifest (root, preset, 1)),
                 "publish the unmeasured Version");

        ref::ReferenceComparisonController controller (root);
        controller.configure ({ "missing-v-level", {}, 42, true }, 48000, 2);
        controller.setEditorPresented (true);
        controller.observeTransport (0, true, false);
        control::await ([&] { return !controller.snapshot().versions.empty(); }, "unmeasured Version arrives");
        require (controller.selectVersion (controller.snapshot().versions.front().id), "select unmeasured Version");
        require (controller.selectVisualSlot (1), "present the unmeasured Version");
        control::await ([&] {
            const auto state = controller.snapshot();
            return state.versionSelection && state.versionSelection->rejectionCode == ref::versionLevelUnavailable;
        }, "missing max True Peak is distinct from a position search");
        require (! controller.requestAudition (1, -14, -2), "unmeasured V does not audition");
        const auto state = controller.snapshot();
        require (state.audibleComparisonSlot == 0 && ! state.pendingAudition.waiting()
            && state.pendingAudition.stage == ref::PendingAuditionView::Stage::sourceLevelUnavailable,
            "A stays live and the existing missing-level notice replaces the wait");
    }
}
