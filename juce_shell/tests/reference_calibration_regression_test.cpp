#include "ReferenceControllerTestAccess.h"
#include "reference_runtime_v2_analysis_test_support.h"
#include "../src/reference_audition/ReferenceComparisonController.h"
#include "reference_whole_song_fixture.h"
#include "reference_library_manifest_fixture.h"
#include "ReferenceWholeSongInputClock.h"
#include "ReferenceBlindPressFixture.h"
#include <chrono>
#include <cmath>
#include <iostream>

namespace
{
juce::var calibrationReceipt (ref::ReferenceComparisonController& controller, const WholeSongFixture& fixture,
                              const juce::File& root, int host = 0)
{
    controller.observeTransport (host, true, true);
    hypha::tests::reference_control::await ([&] { return controller.snapshot().blindEligible; }, "Version preparation completes before Blind");
    const auto before = root.getChildFile ("library/events").findChildFiles (juce::File::findFiles, true, "*.json");
    require (controller.startBlind (-22, -6), "calibrated Version Blind starts");
    juce::AudioBuffer<float> input (2, 1024);
    for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, 0, 1024);
    require (controller.renderSelectedB (input, host, true, true, true), "confirm calibration receipt on actual audio callback");
    juce::var trial;
    hypha::tests::reference_control::await ([&] {
        controller.observeTransport (host, true, true);
        for (const auto& file : root.getChildFile ("library/events").findChildFiles (juce::File::findFiles, true, "*.json"))
            if (!before.contains (file))
            {
                const auto event = juce::JSON::parse (file);
                if (event["event_type"] == "blind_compare_started") trial = event["payload"]["trial_start"];
            }
        return ! trial.isVoid();
    }, "read immutable accepted calibration");
    require (! controller.aInputFeeding(), "A is not handed to the observation while the Version Blind runs");
    controller.observeTransport (0, false, false); controller.endBlind();
    // 2026-10-04：終了の時点では V がまだ出力を持つ（A へ戻す途中）。そのあいだも、戻し終えた後も、
    // A は観測へ戻る（戻らないと V の画面が空、B・C の A の値が止まる）。
    require (controller.aInputFeeding(), "A goes back to the observation as soon as the Version Blind is ended");
    controller.observeAInput (input, 0, false, false, true);
    hypha::tests::reference_control::await ([&] {
        controller.observeTransport (0, false, false);
        const auto state = controller.snapshot();
        return ! state.aCaptureAvailable && state.blindPhase == ref::BlindPhase::inactive;
    }, "paused capture discontinuity is consumed before the next exact four-second observation");
    require (controller.aInputFeeding(), "A stays with the observation after the Version Blind has returned its output");
    return trial;
}

void feedPassage (ref::ReferenceComparisonController& controller, const WholeSongFixture& fixture,
                  int sourceStart, int hostStart, float gain, const char* label,
                  bool duringBlind = false)
{
    namespace control = hypha::tests::reference_control;
    const auto& version = control::roleFor (controller, {1});
    const auto& capture = control::captureFor (version, {});
    const auto previous = capture.currentAudio();
    juce::AudioBuffer<float> input (2, 256);
    // Consume the seek discontinuity before the exact passage. Otherwise its
    // first queued block can be discarded with the previous capture on a slow worker.
    input.clear();
    controller.observeAInput (input, hostStart, false, false, true);
    control::await ([&] {
        controller.observeTransport (hostStart, true, true);
        return ! controller.snapshot().aCaptureAvailable
            && ! capture.currentAudio() && capture.observationQueueDrained();
    }, "the preceding capture retires before a new passage starts");
    const auto origin = std::chrono::steady_clock::now();
    // Four seconds is the observation's content length, not a completion budget.
    for (int frame = 0; frame < 192000; frame += 256)
    {
        if (frame % 2048 == 0)
            control::await ([&] {
                for (int role = 1; role <= 3; ++role)
                    if (! control::captureFor (control::roleFor (controller, {role}), {})
                            .observationQueueDrained()) return false;
                return true;
            }, "capture consumers acknowledge input before the next burst");
        for (int c = 0; c < 2; ++c)
            input.copyFrom (c, 0, fixture.audio, c, sourceStart + frame, 256);
        input.applyGain (gain);
        controller.observeTransport (hostStart + frame, true, true);
        controller.observeAInput (input, hostStart + frame, true, true, true);
        const auto due = origin + std::chrono::microseconds (
            static_cast<std::int64_t> (frame + 256) * 1000000 / 48000);
        if (std::chrono::steady_clock::now() < due) std::this_thread::sleep_until (due);
    }
    const bool completed = control::waitUntil (
        std::chrono::steady_clock::now() + std::chrono::minutes (5), [&] {
            controller.observeTransport (hostStart + 191744, true, true);
            const auto state = controller.snapshot();
            const auto audio = capture.currentAudio();
            if (! audio || audio == previous || audio->startSample != hostStart) return false;
            if (duringBlind) return state.blindPhase == ref::BlindPhase::invalidated;
            const auto calibrated = control::calibrationFor (version, {});
            return state.versionReady && state.aCaptureAvailable && calibrated.eligible
                && calibrated.aStartSample == hostStart && calibrated.bStartSample == sourceStart
                && calibrated.aCuePcmSha256 == audio->cuePcmSha256;
        });
    if (! completed)
        std::cerr << "calibration stalled label=" << label << " rejection=" << controller.snapshot().rejectionCode << '\n';
    require (completed, "new observation must finish acoustic calibration");
}

void observationBoundaries()
{
    auto old = std::make_shared<ref::RuntimeACaptureAudio>();
    old->sampleRateHz = 48000; old->channels = 2; old->frameCount = 192000; old->cuePcmSha256 = "same";
    old->interleaved.resize (384000, 0.1f);
    ref::CalibrationObservation observations; observations.remember (old, 0, 48000);
    auto next = *old; next.startSample = 48000;
    require (ref::referenceObservationIdentity (*old) != ref::referenceObservationIdentity (next), "same PCM at another host position is a different observation");
    require (!observations.changed (next, 0, 48000), "unchanged repeated passage retains fixed calibration");
    for (auto& value : next.interleaved) value += 1.0e-6f;
    require (!observations.changed (next, 0, 48000), "dither does not cause gain chasing");
    for (auto& value : next.interleaved) value = 0.05f;
    require (observations.changed (next, 0, 48000), "gain edits in a corresponding passage invalidate calibration");
    require (!observations.changed (next, 192000, 48000), "different musical positions do not invent a gain edit");
    require (observations.changed (next, 44100, 44100) == false, "different source rate does not compare incompatible evidence");
    observations.clear(); require (!observations.changed (next, 0, 48000), "reconfiguration clears prior observations");
}

// 較正の済んだ V の試聴の道具（Kirin OS の 1 つの Version の公開・位置合わせ・音量の較正まで）。
std::unique_ptr<ref::ReferenceComparisonController> calibratedController (const juce::File& root, WholeSongFixture& fixture, int* nextPosition = nullptr,
                                                                     double measuredPeak = -6.0)
{
    require (root.createDirectory().wasOk(), "calibration fixture directory");
    const auto file = root.getChildFile ("version.wav");
    const juce::String recording = "22222222-2222-4222-8222-222222222222", version = "33333333-3333-4333-8333-333333333333";
    fixture = makeWholeSongFixture (root, file, recording, version);
    if (measuredPeak != -6.0)
    {
        addRuntimeV2MeasurementSummary (fixture.source, -22, measuredPeak);
        fixture.receipt = stageWholeSongArtifact (root, "sources", fixture.source);
    }
    auto preset = bindRuntimeV2WorkVersionPresetToSource ("88888888-8888-4888-8888-888888888888",
        "99999999-9999-4999-8999-999999999999", fixture.receipt, juce::SHA256 (file).toHexString(), fixture.pcmHash,
        recording, version, fixture.audio.getNumSamples());
    auto* p = preset.getDynamicObject(); p->setProperty ("format", "kirin_hypha_reference_library_preset");
    p->setProperty ("version", "1.0"); p->removeProperty ("work_id"); p->removeProperty ("source_preset_artifact");
    preset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
    libraryManifest (root, preset, 1);
    ref::ReferenceComparisonSettings legacy; legacy.viewedSlot = 1;
    legacy.version = { preset["source_template_artifact"]["preset_id"].toString(), preset["checks"][0]["check_id"].toString(),
        preset["checks"][0]["candidates"][0]["candidate_id"].toString(), preset["checks"][0]["candidates"][0]["default_cue_id"].toString() };
    require (writeJson (root.getChildFile ("library/manifest.json"), independentLibraryManifest (root, preset, 2)), "independent measured Version catalog");
    auto owned = std::make_unique<ref::ReferenceComparisonController> (root);
    auto& controller = *owned;
    controller.restoreSettings (legacy);
    controller.configure ({ "calibration-post", {}, 42, true }, 48000, 2);
    controller.setPresented (true);
    require (hypha::tests::reference_control::waitUntil (
        std::chrono::steady_clock::now() + std::chrono::minutes (5),
        [&] { return ! controller.snapshot().versions.empty(); }), "the Version catalog publishes");
    require (controller.snapshot().versions.size() == 1 && controller.snapshot().checkSelection->checkTargets.empty(),
             "B remains selectable without any C checks");
    require (!controller.snapshot().bSelected, "legacy restoration never auto-auditions");
    int position = 0;
    WholeSongInputClock clock;
    require (clock.waitFor (controller, fixture, position, [] (const auto& view) {
        return view.versionReady;
    }), "initial position and gain calibration");
    if (nextPosition) *nextPosition = position;
    return owned;
}

// DAW の状態の読み込みで終わった VERSION BLIND：V が出力を返すまではほかの Blind を断り、返したら A を観測へ戻す。
void versionBlindReloadEnds (const juce::File& sandbox)
{
    WholeSongFixture fixture;
    auto owned = calibratedController (sandbox.getChildFile ("calibration-reload"), fixture);
    auto& controller = *owned;
    controller.observeTransport (0, true, true);
    hypha::tests::reference_control::await ([&] { return controller.snapshot().blindEligible; }, "Version preparation completes before Blind");
    require (controller.startBlind (-22, -6), "a Version Blind that a state reload ends");
    juce::AudioBuffer<float> input (2, 1024);
    for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, 0, 1024);
    require (controller.renderSelectedB (input, 0, true, true, true), "the reloaded trial is heard");
    controller.restoreSettings (controller.savedSettings());
    require (! controller.reserveLocalBlind(), "another Blind waits until V has returned its output");
    hypha::tests::reference_control::await ([&] {
        controller.observeTransport (0, false, false); controller.servicePendingAudition (-23.0, -6.0, false);
        return controller.snapshot().blindPhase == ref::BlindPhase::inactive && controller.aInputFeeding();
    });
    require (controller.snapshot().blindPhase == ref::BlindPhase::inactive && controller.aInputFeeding(),
             "A goes back to the observation when a state reload ends the Version Blind");
    require (controller.reserveLocalBlind(), "the Blind slot is free once V has returned its output");
    controller.releaseLocalBlind (0);
}

// 静かな B の曲（A を下げないと合わない）を、V の道具の B セットに置く（manifest の revision 2 に続く sets）。
void writeQuietBSet (const juce::File& root)
{
    const auto file = root.getChildFile ("quiet-b.wav");
    {
        juce::WavAudioFormat format;
        auto stream = file.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (stream.release(), 48'000, 2, 32, {}, 0));
        juce::AudioBuffer<float> data (2, 96'000);
        for (int channel = 0; channel < 2; ++channel) juce::FloatVectorOperations::fill (data.getWritePointer (channel), 0.1f, 96'000);
        require (writer && writer->writeFromAudioSampleBuffer (data, 0, 96'000), "quiet B song samples");
    }
    const auto hash = juce::SHA256 (file).toHexString();
    const auto pcm = juce::String::repeatedString ("5", 64);
    auto runtimeSource = makeRuntimeV2Source (file, hash, pcm);
    addRuntimeV2MeasurementSummary (runtimeSource, -18.0, -2.0);
    const auto source = stageRuntimeV2Artifact (root, "sources", runtimeSource);
    auto* identity = new juce::DynamicObject();
    identity->setProperty ("catalog_reference_id", "catalog:source-test");
    identity->setProperty ("sha256_file", hash); identity->setProperty ("sha256_pcm", pcm);
    auto* artifact = new juce::DynamicObject();
    artifact->setProperty ("relative_path", source.relativePath);
    artifact->setProperty ("sha256", source.sha256); artifact->setProperty ("bytes", source.bytes);
    auto* cue = new juce::DynamicObject();
    cue->setProperty ("cue_id", "45454545-4545-4545-8545-454545454545"); cue->setProperty ("label", "Full track");
    cue->setProperty ("sample_rate_hz", 48'000); cue->setProperty ("start_sample", 0);
    cue->setProperty ("end_sample", 96'000); cue->setProperty ("loop_enabled", true);
    auto* song = new juce::DynamicObject();
    song->setProperty ("candidate_id", "56565656-5656-4656-8656-565656565656");
    song->setProperty ("display_name", "Quiet ref"); song->setProperty ("source_kind", "catalog_track");
    song->setProperty ("source_identity", juce::var (identity)); song->setProperty ("source_artifact", juce::var (artifact));
    song->setProperty ("cues", juce::Array<juce::var> { juce::var (cue) });
    song->setProperty ("default_cue_id", "45454545-4545-4545-8545-454545454545");
    song->setProperty ("preparation_status", "prepared");
    auto* set = new juce::DynamicObject();
    set->setProperty ("song_set_id", "67676767-6767-4767-8767-676767676767");
    set->setProperty ("revision_id", "78787878-7878-4878-8878-787878787878");
    set->setProperty ("rank", 1); set->setProperty ("name", "Quiet refs");
    set->setProperty ("songs", juce::Array<juce::var> { juce::var (song) });
    auto* sets = new juce::DynamicObject();
    sets->setProperty ("format", "kirin_hypha_reference_library_sets"); sets->setProperty ("version", "1.0");
    sets->setProperty ("revision", 1); sets->setProperty ("manifest_revision", 2);
    sets->setProperty ("song_sets", juce::Array<juce::var> { juce::var (set) });
    sets->setProperty ("check_sets", juce::Array<juce::var>()); sets->setProperty ("source_ranges", juce::Array<juce::var>());
    require (writeJson (root.getChildFile ("library/sets.json"), juce::var (sets)), "a B set with one quiet song");
}

// A を承認して下げたまま、VERSION BLIND は始めない（R-12・INV-S47：POST を二重に下げない）。断っても何も変えない。
// RETURN の後は始められる。
void versionBlindWaitsForReturn (const juce::File& sandbox)
{
    using hypha::output_owner::Activity;
    const auto root = sandbox.getChildFile ("calibration-lowered");
    require (root.getChildFile ("library").createDirectory().wasOk(), "lowered A fixture directory");
    writeQuietBSet (root);
    WholeSongFixture fixture;
    int position = 0;
    auto owned = calibratedController (root, fixture, &position);
    auto& controller = *owned;
    juce::AudioBuffer<float> output (2, 1024);
    const auto host = [&]
    {
        if (position + 1024 > fixture.audio.getNumSamples()) position = 0;
        const auto at = position;
        for (int c = 0; c < 2; ++c) output.copyFrom (c, 0, fixture.audio, c, at, 1024);
        observeWholeSongFixture (controller, fixture, position);
        controller.renderSelectedB (output, at, true, true, true);
    };
    hypha::tests::reference_control::await ([&] {
        host();
        const auto state = controller.snapshot();
        return state.referenceReady && state.versionReady;
    }, "the quiet B song prepares next to V");
    require (controller.requestAudition (3, -10.0, -12.0), "a B MATCH over the ceiling plays B at the ceiling");
    const auto needed = controller.snapshot().referenceSelection->neededAttenuationDb;
    const auto b = *controller.snapshot().referenceSelection;
    require (needed < 0.0 && controller.approveLowerAAndPlay ({ 3, needed, b.playbackIdentity, b.selectionGeneration, b.matchFailureSerial })
                                 == ref::LowerAApproval::lowered && controller.heldAttenuationDb() < 0.0,
             "the approval lowers A for B");
    require (! controller.startBlind (-22, -6) && ! controller.approveBlindLowerAAndStart (-22, -6),
             "VERSION BLIND does not start while A is lowered (POST is never lowered twice)");
    const auto refused = controller.outputDecision (Activity::versionBlind);
    require (refused.refused() && refused.reason == hypha::output_owner::Reason::returnFirst, "the refusal asks for RETURN first");
    require (controller.snapshot().blindPhase == ref::BlindPhase::inactive && controller.aInputFeeding()
                 && controller.reserveLocalBlind() == false,
             "a refused VERSION BLIND leaves A observed and keeps other Blinds waiting for RETURN too");
    controller.returnAToNormalLevel();
    for (int i = 0; i < 300 && controller.outputDecision (Activity::versionBlind).refused(); ++i) host();
    require (! controller.outputDecision (Activity::versionBlind).refused(), "after RETURN, VERSION BLIND may start");
}
}

static void stoppedVersionBlindDoesNotReuseLowerApproval (const juce::File& sandbox)
{
    WholeSongFixture fixture;
    auto owned = calibratedController (sandbox.getChildFile ("calibration-approval"), fixture, nullptr, -1.0);
    auto& c = *owned;
    c.setEditorPresented (true);
    require (c.selectVisualSlot (1), "F3: open the Version page");
    feedPassage (c, fixture, 0, 0, static_cast<float> (std::pow (10.0, 3.0 / 20.0)), "3 dB approval");
    const int at = 191744;
    c.observeTransport (at, true, false);
    const auto old = c.snapshot();
    require (old.blindLowerAApprovalRequired && std::abs (old.blindRequiredAAttenuationDb - 3.0) < 0.1,
        "F3: stopped screen offers precisely 3 dB before the user acts");
    const auto press = blindPress (old);
    const auto id = c.requestBlind (press, true, false);
    require (id && c.startView().id == id && !c.startView().trial.valid(), "F3: approving 3 dB while stopped only reserves");
    feedPassage (c, fixture, 0, 0, static_cast<float> (std::pow (10.0, 9.0 / 20.0)), "9 dB recalibration");
    const auto next = c.snapshot();
    require (next.blindLowerAApprovalRequired && std::abs (next.blindRequiredAAttenuationDb - 9.0) < 0.1
        && next.versionSelection->blindCalibrationGeneration != press.shownApproval.calibration,
            "F3: a real gain edit republishes a fresh 9 dB offer for the same Version");
    c.servicePendingAudition (-22, -2, true);
    require (c.startView().id == 0 && !c.startView().trial.valid()
        && c.snapshot().blindLowerAApprovalRequired && !c.requestBlind (press, true, true),
        "F3: the old approval cannot start a trial and the new approval remains available");
    juce::AudioBuffer<float> input (2, 256);
    for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, fixture.audio, ch, at, 256);
    require (!c.renderSelectedB (input, at, true, true, true), "F3: no lowering occurs without a fresh approval");
    for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
        require (input.getSample (ch, f) == fixture.audio.getSample (ch, at + f), "F3: every dry A sample is unchanged");

    ref::nextBlindSideForTest = 0;
    const auto fresh = c.requestBlind (blindPress (c.snapshot()), true, true);
    require (fresh != 0, "G1: explicitly approve the current approximately 9 dB");
    // The recalibration passage ended with the block [at, at + 256). A playing host goes on from
    // the next sample; sending `at` again would be a repeated block, which the capture treats as a seek.
    int blockStart = at + 256;
    auto lastCallback = std::chrono::steady_clock::now();
    const auto playingCallback = [&] {
        require (blockStart + 256 <= fixture.audio.getNumSamples(), "G1: the fixture still has audio for a playing host");
        for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, fixture.audio, ch, blockStart, 256);
        input.applyGain (static_cast<float> (std::pow (10.0, next.blindRequiredAAttenuationDb / 20.0)));
        c.observeTransport (blockStart, true, true);
        c.observeAInput (input, blockStart, true, true, true);
        blockStart += 256;
        lastCallback = std::chrono::steady_clock::now();
    };
    playingCallback();
    // Preparation runs on the Reference workers. Ask for the start until this same request has
    // started; a request that is no longer the approved one fails at once. While waiting, the
    // host keeps playing (a later consecutive block at most every 200 ms keeps the heartbeat).
    const bool started = hypha::tests::reference_control::waitUntil (
        std::chrono::steady_clock::now() + std::chrono::seconds (60), [&] {
            if (std::chrono::steady_clock::now() - lastCallback >= std::chrono::milliseconds (200)) playingCallback();
            c.servicePendingAudition (-22, -2, true);
            require (c.startView().id == fresh, "G1: the approved request stays reserved until its trial starts");
            return c.startView().trial.valid();
        });
    if (! started)
        std::cout << "G1: the approved request was still waiting after 60 s; blocks sent after approval="
                  << (blockStart - at) / 256 - 1 << std::endl;
    require (c.startView().id == fresh && c.startView().trial.valid(), "G1: the approved trial starts");
    const auto aGain = static_cast<float> (std::pow (10.0, next.blindRequiredAAttenuationDb / 20.0));
    const auto turn = [&] (bool permitted, float outputGain) {
        for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, fixture.audio, ch, blockStart, 256);
        input.applyGain (aGain); // same input previously calibrated at +9 dB
        c.observeTransport (blockStart, true, true);
        c.observeAInput (input, blockStart, true, true, permitted);
        c.renderSelectedB (input, blockStart, true, permitted, permitted);
        for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
            require (std::abs (input.getSample (ch,f) - fixture.audio.getSample (ch, blockStart + f) * aGain * outputGain) < 1.0e-6f,
                "G1: only explicit END restores full-level A after bypass");
        blockStart += 256;
    };
    turn (true, 1.0f / aGain);
    require (c.snapshot().activeBlindStimulus == 1, "G1: the lowered A was actually heard before bypass");
    turn (false, 1.0f);
    c.servicePendingAudition (-22, -2, true);
    require (c.startView().id == fresh && c.snapshot().blindPhase == ref::BlindPhase::invalidated,
        "G1: bypass invalidates comparison, not the visible END or attenuation");
    turn (true, 1.0f / aGain);
    c.servicePendingAudition (-22, -2, true);
    turn (true, 1.0f / aGain);
    require (c.endBlindRequest (fresh), "G1: the original numbered END is still actionable");
    turn (true, 1.0f);
}

void testReferenceCalibrationRegressions (const juce::File& sandbox);
void testReferenceCalibrationRegressions (const juce::File& sandbox)
{
    observationBoundaries();
    stoppedVersionBlindDoesNotReuseLowerApproval (sandbox);
    const auto root = sandbox.getChildFile ("calibration-regressions");
    WholeSongFixture fixture;
    auto owned = calibratedController (root, fixture);
    auto& controller = *owned;
    require (controller.savedSettings().version.target() == controller.snapshot().versions[0].id,
             "legacy C-based B choice migrates through its immutable receipt after C removal");
    const auto initial = calibrationReceipt (controller, fixture, root);
    const int a = static_cast<int> (initial["calibration"]["a"]["start_sample"]);
    const int b = static_cast<int> (initial["calibration"]["b"]["start_sample"]);
    feedPassage (controller, fixture, b, a, 0.5f, "gain-edit");
    require (controller.selectB (-28.0206, -12.0206), "B is available after repeated-passage gain edit");
    const auto corrected = controller.snapshot().appliedGainDb;
    require (std::abs (corrected + 6.0205999) < 0.01, "B gain follows the revised A calibration, not the old 0 dB receipt");
    // REF を離れる・窓を閉じるときも endBlind が呼ばれる。Blind が無ければ、聴いている V を止めない。
    controller.endBlind();
    require (controller.snapshot().bSelected, "leaving REF or closing the window keeps the V audition");
    controller.selectA();
    const auto gained = calibrationReceipt (controller, fixture, root);
    const auto hash = gained["sources"]["a"]["observation_pcm_sha256"].toString();
    const int gainedA = static_cast<int> (gained["calibration"]["a"]["start_sample"]);
    const int gainedB = static_cast<int> (gained["calibration"]["b"]["start_sample"]);
    feedPassage (controller, fixture, gainedB, gainedA + 48000, 0.5f, "relocation");
    const auto moved = calibrationReceipt (controller, fixture, root, gainedA + 48000);
    require (moved["sources"]["a"]["observation_pcm_sha256"] == hash, "relocation reuses exactly the same PCM hash");
    require (static_cast<int> (moved["calibration"]["a"]["start_sample"]) == gainedA + 48000
        && static_cast<int> (moved["calibration"]["b"]["start_sample"]) == gainedB,
        "identical PCM moved by one second receives a new host/source map");
    // END consumed a real discontinuity; supply fresh PCM before starting the next trial.
    feedPassage (controller, fixture, gainedB, gainedA + 48000, 0.5f, "prepare after calibration receipt");
    controller.observeTransport (gainedA + 48000, true, true); hypha::tests::reference_control::await ([&] { return controller.snapshot().blindEligible; }, "Version preparation completes before Blind");
    require (controller.startBlind (-28, -12), "start trial before another live A edit");
    juce::AudioBuffer<float> trialInput (2, 256); trialInput.clear();
    require (controller.renderSelectedB (trialInput, gainedA + 48000, true, true, true), "arm active trial on audio callback");
    feedPassage (controller, fixture, gainedB, gainedA + 48000, 1.0f,
                 "blind-live-edit", true);
    require (!controller.answerBlind (1), "changed A cannot produce a valid Blind answer");
    controller.observeTransport (0, false, false); controller.endBlind();
    hypha::tests::reference_control::await ([&] { return ! (controller.snapshot().blindPhase != ref::BlindPhase::inactive); });
    require (controller.snapshot().blindPhase == ref::BlindPhase::inactive, "invalidated trial still has an END exit");
    require (controller.aInputFeeding(), "A goes back to the observation after an invalidated trial is ended");
    // VERSION BLIND が END を通らずに終わっても、A は観測へ戻り、ほかの Blind を締め出したままにしない。
    const auto startEndingTrial = [&] (const char* what)
    {
        // Blind が終わると V の位置合わせはやり直しになる。ほかの試験と同じく、始める前に A の区間を流す。
        feedPassage (controller, fixture, gainedB, gainedA + 48000, 0.5f, what);
        hypha::tests::reference_control::await ([&] {
            controller.observeTransport (gainedA + 48000, true, true); return controller.snapshot().versionReady;
        });
        controller.observeTransport (gainedA + 48000, true, true); hypha::tests::reference_control::await ([&] { return controller.snapshot().blindEligible; }, "Version preparation completes before Blind");
        if (! controller.startBlind (-28, -12))
        {
            const auto state = controller.snapshot();
            std::cerr << what << ": ready " << state.versionReady << " phase " << static_cast<int> (state.blindPhase)
                      << " reason " << state.rejectionCode << '\n';
            require (false, what);
        }
    };
    // 聴く前に終わった Blind（最初の block が bypass・書き出しで鳴らせず、作業スレッドが取り消す）。
    startEndingTrial ("a Version Blind that ends before it is heard");
    require (! controller.aInputFeeding(), "A pauses while the Version Blind starts");
    juce::AudioBuffer<float> bypassed (2, 256); bypassed.clear();
    controller.renderSelectedB (bypassed, gainedA + 48000, true, false, true);
    hypha::tests::reference_control::await ([&] {
        controller.observeTransport (gainedA + 48000, true, true); controller.servicePendingAudition (-23.0, -6.0, true);
        return controller.snapshot().blindPhase == ref::BlindPhase::inactive && controller.aInputFeeding();
    });
    require (controller.snapshot().blindPhase == ref::BlindPhase::inactive && controller.aInputFeeding(),
             "A goes back to the observation when a Version Blind ends before it is heard");
    require (controller.reserveLocalBlind(), "the Blind slot is free after an unheard Version Blind");
    controller.releaseLocalBlind (0);
    owned.reset();
    versionBlindReloadEnds (sandbox);
    versionBlindWaitsForReturn (sandbox);
    std::cout << "calibration regressions: gain " << corrected << " dB; relocated identical PCM 48000 samples, mapping error 0 samples\n";
}
