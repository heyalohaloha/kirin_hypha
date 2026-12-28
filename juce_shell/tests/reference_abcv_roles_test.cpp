#include "ReferenceControllerTestAccess.h"
// A／B／C／V の 4 役。B（REF）は Hypha に届いた B セットの曲を、A の直近 10 秒に追従する gain で
// 鳴らす。同時に鳴るのは 1 役。B のまま曲を替えると、新しい曲が準備でき次第 B のまま鳴る。
#include "reference_runtime_v2_analysis_test_support.h"
#include "../src/reference_audition/ReferenceComparisonController.h"
#include "../src/reference_audition/ReferenceCheckMenuChoice.h"
#include "reference_whole_song_fixture.h"
#include "reference_library_manifest_fixture.h"
#include "reference_rt_probe.h"
#include "ReferenceRefusedBesideTest.h"
#include <tuple>

void testReferenceRoles (const juce::File&);

namespace
{
struct Song { juce::File file; juce::String hash, pcm, candidateId; ref::RuntimeContentReceipt source; };

// 2 秒の一定の値の曲。channels は 1 か 2、rate は元の音の sample rate。
Song writeSong (const juce::File& root, const juce::String& name, float level, double lufs, const juce::String& candidateId,
                int channels = 2, int rate = 48'000)
{
    Song song { root.getChildFile (name + ".wav"), {}, juce::String::repeatedString (name.getLastCharacters (1), 64), candidateId, {} };
    {
        juce::WavAudioFormat format;
        auto stream = song.file.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
            stream.release(), rate, static_cast<unsigned int> (channels), 32, {}, 0));
        juce::AudioBuffer<float> data (channels, rate * 2);
        for (int channel = 0; channel < channels; ++channel) juce::FloatVectorOperations::fill (data.getWritePointer (channel), level, rate * 2);
        require (writer && writer->writeFromAudioSampleBuffer (data, 0, rate * 2), "song samples");
    }
    song.hash = juce::SHA256 (song.file).toHexString();
    auto source = makeRuntimeV2Source (song.file, song.hash, song.pcm);
    auto* audio = source["audio"].getDynamicObject();
    audio->setProperty ("channels", channels);
    audio->setProperty ("sample_rate_hz", rate);
    audio->setProperty ("total_sample_frames", rate * 2);
    addRuntimeV2MeasurementSummary (source, lufs, -6.0);
    song.source = stageRuntimeV2Artifact (root, "sources", source);
    return song;
}

juce::var candidate (const Song& song, const juce::String& name, const juce::String& cueId)
{
    auto* identity = new juce::DynamicObject();
    identity->setProperty ("catalog_reference_id", "catalog:source-test");
    identity->setProperty ("sha256_file", song.hash);
    identity->setProperty ("sha256_pcm", song.pcm);
    auto* artifact = new juce::DynamicObject();
    artifact->setProperty ("relative_path", song.source.relativePath);
    artifact->setProperty ("sha256", song.source.sha256);
    artifact->setProperty ("bytes", song.source.bytes);
    auto* cue = new juce::DynamicObject();
    cue->setProperty ("cue_id", cueId);
    cue->setProperty ("label", "Chorus");
    cue->setProperty ("sample_rate_hz", 48'000);
    cue->setProperty ("start_sample", 0);
    cue->setProperty ("end_sample", 96'000);
    cue->setProperty ("loop_enabled", true);
    auto* object = new juce::DynamicObject();
    object->setProperty ("candidate_id", song.candidateId);
    object->setProperty ("display_name", name);
    object->setProperty ("source_kind", "catalog_track");
    object->setProperty ("source_identity", juce::var (identity));
    object->setProperty ("source_artifact", juce::var (artifact));
    object->setProperty ("cues", juce::Array<juce::var> { juce::var (cue) });
    object->setProperty ("default_cue_id", cueId);
    object->setProperty ("preparation_status", "prepared");
    return juce::var (object);
}

juce::var songSets (const juce::String& setId, const juce::Array<juce::var>& songs)
{
    auto* set = new juce::DynamicObject();
    set->setProperty ("song_set_id", setId);
    set->setProperty ("revision_id", "77777777-7777-4777-8777-777777777771");
    set->setProperty ("rank", 1);
    set->setProperty ("name", "Mastering refs");
    set->setProperty ("songs", songs);
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "kirin_hypha_reference_library_sets");
    root->setProperty ("version", "1.0");
    root->setProperty ("revision", 1);
    root->setProperty ("manifest_revision", 1);
    root->setProperty ("song_sets", juce::Array<juce::var> { juce::var (set) });
    root->setProperty ("check_sets", juce::Array<juce::var>());
    root->setProperty ("source_ranges", juce::Array<juce::var>());
    return juce::var (root);
}

KirinMeterHistoryEntry window (double lufs)
{
    KirinMeterHistoryEntry value {};
    value.measurement_epoch = 1; value.run_id = 1; value.observation_count = 1;
    value.resolution = KIRIN_METER_HISTORY_10_HZ;
    value.lufs_m = { lufs, lufs, lufs };
    value.true_peak = { -3.0, -3.0, -3.0 };
    return value;
}

juce::var libraryPreset (const Song& checkSong)
{
    auto preset = bindRuntimeV2PresetToSource ("88888888-8888-4888-8888-888888888888", "99999999-9999-4999-8999-999999999999",
                                               checkSong.source, checkSong.hash, checkSong.pcm);
    auto* object = preset.getDynamicObject();
    object->setProperty ("format", "kirin_hypha_reference_library_preset");
    object->setProperty ("version", "1.0");
    object->removeProperty ("work_id"); object->removeProperty ("source_preset_artifact");
    preset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
    return preset;
}

// mono の曲を stereo の track の B（B セットの曲）と C（Check、44.1 kHz で rate を変換する）で鳴らす。左右は bit で
// 同じ sample。MATCH は Kirin OS の値（1 ch で測った値）に dual mono の +3.0103 LU を足して合わせる。
// stereo の曲を mono の track では B も C も断る（勝手に混ぜない）。
void monoSongsOnStereoTrack (const juce::File& sandbox)
{
    namespace control = hypha::tests::reference_control;
    const auto deadline = [] { return std::chrono::steady_clock::now() + std::chrono::minutes (5); };
    // 曲の channels の library：B の曲（48 kHz）と C の Check（44.1 kHz）。
    const auto publish = [&sandbox] (const juce::String& name, int songChannels)
    {
        const auto root = sandbox.getChildFile (name);
        require (root.createDirectory().wasOk(), "mono fixture directory");
        const auto song = writeSong (root, "mono4", 0.1f, -18.0, "44444444-4444-4444-8444-444444444444", songChannels);
        const auto checkSong = writeSong (root, "mono5", -0.25f, -20.0, "55555555-5555-4555-8555-555555555555", songChannels, 44'100);
        auto preset = libraryPreset (checkSong);
        auto* cue = preset["checks"][0]["candidates"][0]["cues"][0].getDynamicObject();
        cue->setProperty ("sample_rate_hz", 44'100);
        cue->setProperty ("end_sample", 88'200);
        require (writeJson (root.getChildFile ("library/sets.json"), songSets ("66666666-6666-4666-8666-666666666662",
                     { candidate (song, "Mono song", "44444444-4444-4444-8444-444444444445") }))
                 && writeJson (root.getChildFile ("library/manifest.json"), libraryManifest (root, preset, 1)),
                 "a library with a B song and a Check");
        return root;
    };
    const auto monoSongs = publish ("abcv-mono", 1), stereoSongs = publish ("abcv-mono-stereo-songs", 2);
    for (const int channels : { 2, 1 })
    {
        ref::ReferenceComparisonController controller (channels == 2 ? monoSongs : stereoSongs, [] (bool) { return true; });
        controller.configure ({ "abcv-mono-" + juce::String (channels), {}, 42, true }, 48'000, channels);
        controller.setPresented (true);
        juce::AudioBuffer<float> block (channels, 480);
        std::int64_t position = 0;
        const auto host = [&]
        {
            block.clear();
            beginReferenceRtProbe();
            controller.observeTransport (position, true, true);
            controller.observeAInput (block, position, true, true, true);
            controller.renderSelectedB (block, position, true, true, true);
            require (endReferenceRtProbe() == 0, "a mono song adds no heap operations to the audio callback");
            position += block.getNumSamples();
            for (int frame = 0; frame < block.getNumSamples(); ++frame)
                require (block.getSample (0, frame) == block.getSample (channels - 1, frame), "a mono song plays bit identical on both channels");
        };
        host();
        if (channels == 1)
        {
            const auto refused = [] (const auto& role) { return role != nullptr && role->rejectionCode == "channel_layout_unsupported"; };
            require (control::waitUntil (deadline(), [&] {
                const auto s = controller.snapshot(); return refused (s.referenceSelection) && refused (s.checkSelection); }),
                     "stereo songs on a mono track are refused for B and C instead of mixed down");
            continue;
        }
        require (control::waitUntil (deadline(), [&] { const auto s = controller.snapshot(); return s.referenceReady && s.checkReady; }),
                 "a mono B song and a mono Check prepare on a stereo track");
        constexpr double dualMono = 3.010299956639812;
        // 鳴らす前の読み：B の一覧の曲と C は、鳴らすときと同じ量を持つ（画面の押したときの gain が跳ばない）。
        const auto before = controller.snapshot();
        require (before.songSets.size() == 1 && before.songSets[0].facts.size() == 1
                     && std::abs (before.songSets[0].facts[0].playbackLoudnessOffsetLu - dualMono) < 1.0e-9
                     && before.checkSelection != nullptr && std::abs (before.checkSelection->sourceLoudnessOffsetLu - dualMono) < 1.0e-9,
                 "a mono B song and a mono Check carry the dual mono offset before they play");
        for (const auto& [slot, level, lufs] : { std::tuple { 3, 0.1, -18.0 }, std::tuple { 2, -0.25, -20.0 } })
        {
            require (controller.requestAudition (slot, -14.0, -2.0), "the mono role plays");
            host(); host();
            const auto state = controller.snapshot();
            const auto& role = slot == 3 ? state.referenceSelection : state.checkSelection;
            const auto gainDb = -14.0 - (lufs + dualMono);
            require (state.audibleComparisonSlot == slot && role != nullptr && std::abs (role->appliedGainDb - gainDb) < 1.0e-6
                         && std::abs (role->adjustedBIntegratedLoudness + 14.0) < 1.0e-6,
                     "the mono role's MATCH is A - (Kirin OS value + 3.0103)");
            require (std::abs (block.getSample (0, 479) - level * std::pow (10.0, gainDb / 20.0)) < 1.0e-4,
                     "the mono role sounds at the matched gain on both channels");
        }
        controller.selectA();
        host(); host();
    }
    std::cout << "Reference mono songs on B and C PASS\n";
}
}

static void rolesShareOneOutput (const juce::File& sandbox)
{
    const auto root = sandbox.getChildFile ("abcv-roles");
    require (root.createDirectory().wasOk(), "roles fixture directory");
    const juce::String setId = "66666666-6666-4666-8666-666666666661";
    const auto first = writeSong (root, "song1", 0.1f, -18.0, "11111111-1111-4111-8111-111111111111");
    const auto second = writeSong (root, "song2", 0.2f, -16.0, "22222222-2222-4222-8222-222222222222");
    const auto checkSong = writeSong (root, "check3", -0.25f, -18.0, "33333333-3333-4333-8333-333333333333");
    auto preset = libraryPreset (checkSong);
    auto verse = preset["checks"][0]["candidates"][0]["cues"][0].clone();  // C の 2 つ目の Cue（C の選択の替え）
    verse.getDynamicObject()->setProperty ("cue_id", "77777777-7777-4777-8777-777777777778");
    verse.getDynamicObject()->setProperty ("label", "Verse");
    verse.getDynamicObject()->setProperty ("end_sample", static_cast<juce::int64> (48'000));
    preset["checks"][0]["candidates"][0]["cues"].getArray()->add (verse);
    require (writeJson (root.getChildFile ("library/sets.json"), songSets (setId, {
                 candidate (first, "Song 1", "44444444-4444-4444-8444-444444444441"),
                 candidate (second, "Song 2", "44444444-4444-4444-8444-444444444442") }))
             && writeJson (root.getChildFile ("library/manifest.json"), libraryManifest (root, preset, 1)),
             "a library with one B set");

    std::atomic<int> owners { 0 };
    bool refuseAudition = false;
    ref::ReferenceComparisonController controller (root, [&] (bool active)
    { owners += active ? 1 : -1; require (owners >= 0 && owners <= 1, "the roles share one audition owner"); return true; },
    {}, {}, [&] () -> hypha::output_owner::States
    {
        return refuseAudition
            ? hypha::output_owner::bit (hypha::output_owner::State::record) : 0;
    });
    controller.configure ({ "abcv-roles", {}, 42, true }, 48'000, 2);
    controller.setPresented (true);
    juce::AudioBuffer<float> block (2, 480);
    std::int64_t position = 0;
    float aSounds = 0.0f; // what A carries to the output; the comparison goes on seeing the silent input
    const auto host = [&] (bool playing)
    {
        block.clear();
        beginReferenceRtProbe();
        controller.observeTransport (position, true, playing);
        controller.observeAInput (block, position, true, playing, true);
        for (int c = 0; aSounds != 0.0f && c < 2; ++c) juce::FloatVectorOperations::fill (block.getWritePointer (c), aSounds, 480);
        const bool rendered = controller.renderSelectedB (block, position, true, true, true);
        require (endReferenceRtProbe() == 0, "three roles add no heap operations to the audio callback");
        if (playing) position += block.getNumSamples();
        return rendered;
    };
    const auto wait = [&] (const auto& condition, const char* what)
    {
        // Feed one block per block of audio time, as a host does. A condition that needs more A input must
        // not wait for a publication that only that input can cause, and input must not outrun the analysis
        // on a slow machine: a full queue drops blocks, and the dropped blocks restart the A window.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes (5);
        for (bool ready = false; std::chrono::steady_clock::now() < deadline;)
        {
            const auto next = std::chrono::steady_clock::now() + std::chrono::milliseconds (10);
            host (true);
            hypha::tests::reference_control::waitUntil (std::min (deadline, next),
                [&] { return ready = condition (controller.snapshot()); });
            // Both the last look and the result itself must land inside the five minutes.
            const bool done = ready || condition (controller.snapshot());
            if (done && std::chrono::steady_clock::now() < deadline) return;
        }
        const auto s = controller.snapshot();
        std::cerr << "roles: " << what << " / B " << (s.referenceSelection ? s.referenceSelection->rejectionCode : "-") << '\n';
        require (false, what);
    };
    const auto closeTo = [] (float value, double expected) { return std::abs (value - expected) < 1.0e-4; };
    const auto gain = [] (double db) { return std::pow (10.0, db / 20.0); };

    // B の曲は B の一覧にだけ出て、C の一覧と V の一覧には出ない。最初の曲が選ばれ、前もって準備される。
    wait ([] (const auto& s) { return s.referenceReady && s.checkReady; }, "B and C prepare");
    auto state = controller.snapshot();
    require (state.songSets.size() == 1 && state.songSets[0].songs.size() == 2 && state.selectedSongSetId == setId
                 && state.selectedSongId == state.songSets[0].songs[0].id && state.versions.empty()
                 && std::none_of (state.checkTargets.begin(), state.checkTargets.end(),
                                  [] (const auto& option) { return option.label.contains ("Song 2"); }),
             "the B set songs are listed for B only, and the first song is ready to play");

    // B を押すとすぐ鳴る（MATCH：A −14 − 曲 −18 = +4 dB）。C を押すと B は止まり C だけが鳴る。
    require (controller.requestAudition (3, -14.0, -2.0), "B plays");
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 3 && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)),
             "B sounds at the matched gain");
    require (controller.targetService().importFiles ({ first.file.getFullPathName() })
                 && controller.targetService().waitUntilIdle (30000), "import while B plays");
    auto overlay = controller.snapshot().visualPreferences->overlay();
    require (overlay.all && overlay.find (state.songSets[0].songs[0].id) && overlay.find (state.songSets[0].songs[1].id)
                 && overlay.find (controller.targetService().snapshot().collection.items.back().id),
             "the first ALL includes songs and the imported target");
    require (host (true) && controller.snapshot().audibleComparisonSlot == 3
                 && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)), "import leaves B sounding");
    overlay.lines.erase (std::remove_if (overlay.lines.begin(), overlay.lines.end(), [&state] (const auto& line) {
        return line.id == state.songSets[0].songs[1].id;
    }), overlay.lines.end());
    controller.snapshot().visualPreferences->setOverlay (overlay);
    require (controller.selectVisualSlot (3), "view B while it sounds");
    wait ([] (const auto& s) { return s.visualTimeline && s.visualTimeline->aKirin
                                     && s.visualTimeline->aKirin->frames >= 30; }, "A window for MAKE");
    require (controller.makeTarget(), "MAKE while B plays");
    overlay = controller.snapshot().visualPreferences->overlay();
    require (overlay.all && overlay.find (controller.targetService().snapshot().collection.items.back().id)
                 && ! overlay.find (state.songSets[0].songs[1].id) && host (true) && controller.snapshot().audibleComparisonSlot == 3
                 && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)), "MAKE shows its target and leaves B sounding");
    require (controller.requestAudition (2, -14.0, -2.0), "C plays");
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 2 && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)),
             "only C sounds after C");
    verifyRefusedPressBesideSound (controller, 3, [&] { return host (true) && host (true)
        && controller.snapshot().audibleComparisonSlot == 2 && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)); },
        [&] { wait ([] (const auto& s) { return s.referenceReady && s.referenceSelection && ! s.referenceSelection->sourceRefused; }, "B can be read again"); },
        [&] { aSounds = 0.2f; const bool role = host (true); aSounds = 0.0f; return ! role && block.findMinMax (0, 0, 480) == juce::Range<float> (0.2f, 0.2f) && block.findMinMax (1, 0, 480) == juce::Range<float> (0.2f, 0.2f); });
    require (controller.requestAudition (3, -14.0, -2.0) && host (true) && host (true)
                 && controller.snapshot().audibleComparisonSlot == 3, "back to B");

    // C の選択を替えても、鳴っている B は止めない（C だけを替える）。V を見ているときは V の画面のまま。
    const auto checkState = *controller.snapshot().checkSelection;
    const hypha::reference_audition::CheckMenuChoice openedC (checkState);
    require (openedC.inspect (&checkState) == hypha::reference_audition::CheckMenuChoice::Result::current,
             "the popup held an exact Check receipt before the publication changed");
    require (checkState.cues.size() == 2, "C has two Cues");
    const auto otherCue = checkState.cues[0].id == checkState.cueId ? checkState.cues[1].id : checkState.cues[0].id;
    require (controller.selectVisualSlot (1) && controller.selectCue (otherCue) && controller.snapshot().comparisonSlot == 1,
             "choosing C's Cue from the V page keeps the V page");
    require (host (true) && host (true) && controller.snapshot().audibleComparisonSlot == 3, "changing C's Cue keeps B sounding");
    wait ([&] (const auto& s) { return s.checkReady && s.checkSelection->cueId == otherCue; }, "C prepares its other Cue");
    const auto beforeOldPopup = controller.snapshot();
    using PopupResult = hypha::reference_audition::CheckMenuChoice::Result;
    require (beforeOldPopup.checkSelection->selectionGeneration != checkState.selectionGeneration,
             "a real worker publication replaces the selection between inspection and acceptance");
    // Same unlocked dispatch as the editor: inspect the receipt before entering the ordinary action.
    const auto chooseFromMenu = [&] (const ref::CheckMenuChoice& choice)
    {
        const auto now = controller.snapshot();
        const auto result = choice.inspect (now.checkSelection.get());
        if (result != PopupResult::current) return result;
        if (ref::soundingMenuSlot (now) != 3)
            return controller.selectVisualSlot (2) ? PopupResult::current : PopupResult::refused;
        if (controller.outputDecision (hypha::output_owner::Activity::audition).refused()) return PopupResult::refused;
        controller.selectVisualSlot (2);
        return controller.requestAudition (2, -14.0, -2.0) ? PopupResult::current : PopupResult::refused;
    };
    require (chooseFromMenu (openedC) == PopupResult::changed, "an old receipt never dispatches");
    const auto afterOldPopup = controller.snapshot();
    require (afterOldPopup.comparisonSlot == beforeOldPopup.comparisonSlot
          && afterOldPopup.checkSelection->cueId == beforeOldPopup.checkSelection->cueId
          && afterOldPopup.pendingAudition.slot == beforeOldPopup.pendingAudition.slot
          && afterOldPopup.pendingAudition.waiting() == beforeOldPopup.pendingAudition.waiting()
          && controller.selectedSlot() == 3 && host (true) && controller.outputSlot() == 3
          && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)),
             "stale receipt leaves the page, pending and actual B samples unchanged");
    const auto beforeRefusal = controller.snapshot();
    const ref::CheckMenuChoice currentC (*beforeRefusal.checkSelection);
    require (currentC.inspect (beforeRefusal.checkSelection.get()) == PopupResult::current
          && currentC.playback.isNotEmpty() && beforeRefusal.checkReady && controller.outputSlot() == 3,
             "the current C is prepared while B plays");
    using hypha::tests::reference_control::pendingProbe;
    const auto intent = pendingProbe (controller, {}, true);
    const auto beforePending = controller.snapshot().pendingAudition;
    refuseAudition = true;
    require (chooseFromMenu (currentC) == PopupResult::refused, "ordinary C admission refuses");
    refuseAudition = false;
    const auto afterRefusal = controller.snapshot();
    require (afterRefusal.comparisonSlot == beforeRefusal.comparisonSlot
          && pendingProbe (controller, {}, false) == intent
          && afterRefusal.pendingAudition.stage == beforePending.stage && owners == 1
          && host (true) && controller.outputSlot() == 3
          && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)),
             "refusal keeps the page, old intent and B samples");
    require (chooseFromMenu (currentC) == PopupResult::current && controller.snapshot().comparisonSlot == 2
          && pendingProbe (controller, {}, false) == 0 && host (true) && host (true)
          && controller.outputSlot() == 2 && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)),
             "the playing menu path retires the old intent and sounds C");

    host (false);
    require (controller.requestAudition (3, -14.0, -2.0)
          && controller.snapshot().pendingAudition.slot == 3, "B is pending while stopped");
    const auto stopped = controller.snapshot();
    const ref::CheckMenuChoice stoppedC (*stopped.checkSelection);
    const auto choiceName = stopped.checkSelection->candidateName;
    require (choiceName.isNotEmpty() && chooseFromMenu (stoppedC) == PopupResult::current
          && controller.snapshot().pendingAudition.slot == 2, "choosing C replaces stopped B intent");
    // The host goes on calling: C can need one more block when no worker has anything left to publish.
    wait ([&] (const auto&) {
        require (controller.outputSlot() != 3, "the old queued B never resumes");
        controller.servicePendingAudition (-14.0, -2.0, true);
        return controller.outputSlot() == 2;
    }, "C starts once playback resumes");
    require (host (true) && host (true) && controller.snapshot().audibleComparisonSlot == 2 && controller.snapshot().checkSelection->candidateName == choiceName
          && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)), "resuming plays only the exact named C");
    // C の Cue の切替では、次の Cue と A の窓を準備する間は旧 C を保つ。新しい公開と MATCH の後に次の C を鳴らす。
    require (controller.selectVisualSlot (2) && controller.requestAudition (2, -14.0, -2.0) && host (true) && host (true)
                 && controller.snapshot().audibleComparisonSlot == 2, "C plays before its Cue changes");
    require (controller.selectCue (checkState.cueId) && controller.snapshot().comparisonSlot == 2, "change C's Cue while C sounds");
    host (true);
    require (block.getSample (0, 0) < -0.2f && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)),
             "C retains its approved PCM until the next Cue and A window are ready");
    hypha::tests::reference_control::await ([&] {
        const auto ready = [&] { const auto s = controller.snapshot(); return s.audibleComparisonSlot == 2 && s.checkSelection->cueId == checkState.cueId; };
        if (ready()) return true;
        host (true);
        if (controller.pendingAuditionNeedsService()) controller.servicePendingAudition (-14.0, -2.0, true);
        return ready();
    }, "the requested C Cue never became audible");
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 2 && controller.snapshot().renderedComparisonSlot == 2
                 && controller.snapshot().checkSelection->cueId == checkState.cueId
                 && closeTo (block.getSample (0, 479), -0.25 * gain (4.0)),
             "C continues with the new Cue and its own MATCH");
    require (controller.requestAudition (3, -14.0, -2.0) && host (true) && host (true)
                 && controller.snapshot().audibleComparisonSlot == 3, "back to B again");

    // B のまま別の曲：新しい曲が準備でき次第、新しい MATCH（−14 − −16 = +2 dB）で B のまま鳴る。
    require (controller.selectSong (state.songSets[0].songs[1].id), "choose another song while B sounds");
    host (true);
    require (closeTo (block.getSample (0, 0), 0.1 * gain (4.0))
                 && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)),
             "the previous song keeps playing while its replacement prepares");
    hypha::tests::reference_control::await ([&] {
        host (true);
        if (controller.pendingAuditionNeedsService()) controller.servicePendingAudition (-14.0, -2.0, true);
        return controller.snapshot().selectedSongId == state.songSets[0].songs[1].id
            && closeTo (block.getSample (0, 479), 0.2 * gain (2.0));
    }, "the new B song never reached its own MATCH");
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 3 && closeTo (block.getSample (0, 479), 0.2 * gain (2.0)),
             "the new song sounds as B with its own MATCH");

    // B は A の直近 10 秒に追従する（−20 − −16 = −4 dB）。
    require (controller.followAudition (std::vector<KirinMeterHistoryEntry> (100, window (-20.0)), -2.0)
                 == ref::TrackingAction::move, "B follows A");
    for (int index = 0; index < 8; ++index) host (true);
    require (closeTo (block.getSample (0, 479), 0.2 * gain (-4.0)), "B reaches the followed gain");

    // 止めても B のまま。再生すると同じ曲・同じ gain で戻る。
    require (! host (false) && controller.snapshot().audibleComparisonSlot == 0, "stopping returns to A");
    controller.servicePendingAudition (std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(), false);
    wait ([] (const auto& s) { return s.referenceReady; }, "B prepares again");
    controller.servicePendingAudition (std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(), true);
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 3 && closeTo (block.getSample (0, 479), 0.2 * gain (-4.0)),
             "B resumes with the same song and the same gain");

    // DAW の状態に B の曲が残る。B SET は選んだときだけ残す（選ぶまでは Kirin OS の 1 位に従う）。
    const auto saveAndRead = [&] {
        juce::XmlElement xml ("KirinHyphaState");
        controller.savedSettings().write (xml);
        return ref::ReferenceComparisonSettings::read (xml);
    };
    auto saved = saveAndRead();
    require (saved.reference.target() == state.songSets[0].songs[1].id && saved.songSetId.isEmpty(),
             "the host state keeps the B song, and the B set follows Kirin OS until one is chosen");
    require (! controller.selectSongSet ("aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa") && controller.selectSongSet (setId),
             "only a delivered B set can be chosen");
    saved = saveAndRead();
    require (saved.songSetId == setId && controller.snapshot().selectedSongSetId == setId, "a chosen B set is kept");
    controller.selectA();
    host (true); host (true);
    require (! host (true) && controller.snapshot().audibleComparisonSlot == 0 && ! controller.pendingAuditionNeedsService(),
             "A ends B");

    // 2026-10-03：再生中に曲を替えた直後（新しい曲がまだ公開されていない）に B を押すと、押したことを待たせ、
    // 新しい曲が準備でき次第その MATCH で鳴らす（今までは「準備中」と言うだけで、押したことが消えていた）。
    require (controller.selectSong (state.songSets[0].songs[0].id), "choose the first song while A plays");
    require (controller.requestAudition (3, -14.0, -2.0), "pressing B while the new song is published waits for it");
    hypha::tests::reference_control::await ([&] {
        if (controller.snapshot().audibleComparisonSlot == 3) return true;
        host (true); controller.servicePendingAudition (-14.0, -2.0, true);
        return controller.snapshot().audibleComparisonSlot == 3;
    }, "the waited B press never reached output");
    host (true); host (true);
    require (controller.snapshot().audibleComparisonSlot == 3 && controller.snapshot().selectedSongId == state.songSets[0].songs[0].id
                 && closeTo (block.getSample (0, 479), 0.1 * gain (4.0)),
             "the waited B plays the new song with its own MATCH");
    controller.selectA();
    host (true); host (true);

    // 仕様 A：オフライン書き出しを見たら、停止前の B に自動で戻さない（保留を消す）。
    const auto unknown = std::numeric_limits<double>::quiet_NaN();
    require (controller.requestAudition (3, -14.0, -2.0) && host (true) && host (true), "B plays before an offline render");
    require (! host (false) && controller.auditionHeld(), "stopping keeps the choice");
    controller.noteOfflineRender();
    controller.servicePendingAudition (unknown, unknown, false);
    require (! controller.auditionHeld() && ! controller.pendingAuditionNeedsService(), "an offline render forgets the held B");
    host (true); controller.servicePendingAudition (unknown, unknown, true); host (true);
    require (! host (true) && controller.snapshot().audibleComparisonSlot == 0, "B does not come back after the render");

    // 選んだ曲が B セットから外れても、黙って別の曲に替えない（B の画面が「保存した選択が無い / 選び直す」を出す）。
    auto missing = saveAndRead();
    missing.reference.candidateId = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
    controller.restoreSettings (missing);
    wait ([] (const auto& s) { return s.referenceSelection != nullptr
                                      && s.referenceSelection->rejectionCode == "reference_selection_unavailable"; },
          "a saved song that left the B set is reported");
    require (controller.snapshot().selectedSongId == missing.reference.target(), "the saved song is not silently replaced");
    std::cout << "Reference A/B/C/V roles: B songs, one role at a time, song switch, follow and resume PASS\n";
}

void testReferenceRoles (const juce::File& sandbox)
{
    rolesShareOneOutput (sandbox);
    hypha::tests::reference_control::verifySavedBIdentityWhileRepreparing (sandbox.getChildFile ("abcv-roles"));
    monoSongsOnStereoTrack (sandbox);  // mono の track の確かめは上の stereo の library を読むので後に流す
}
