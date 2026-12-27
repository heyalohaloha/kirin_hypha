#include "PluginEditor.h"

#include <algorithm>
#if ! KIRIN_HYPHA_PRE_DISPLAY
#include "HyphaReferenceEmptySetNotice.h"
#include "HyphaReferenceRuntimeView.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceSpectrumDisplay.h"
#include "HyphaReferenceNotices.h"
#include "HyphaReferenceGuide.h"
#include "reference_audition/ReferenceWholeSongSpectrum.h"
#include "HyphaReferencePendingUI.h"
#include "HyphaReferenceSongChoice.h"
#include "HyphaReferenceRematchWait.h"
#include "HyphaReferenceVersionRows.h"
#include "HyphaKirinPopupMenu.h"
#include "HyphaLanguage.h"
#include "HyphaLuReferenceFacts.h"
#include "HyphaCheckMenuChoice.h"

// A／B／C／V の B（REF）。B を押すと B の画面にして B を鳴らす。REFERENCE SET と曲は B の画面で選ぶ。
using namespace hypha::reference_ui::runtime_view;

void KirinHyphaEditor::wireReferenceRoles()
{
    observatoryView.lu().onReferenceMenu = [this] { showMeterReferenceMenu(); };
    referenceView.onSelectRef = [this]
    {
        if (waitsForAbTail (hypha::output_owner::Activity::audition, hypha::live_compare_ui::AfterTail::referenceB)) return;
        if (outputRefused (hypha::output_owner::Activity::audition)) return;  // a refused press keeps the waiting ones
        const auto waits = takeWaitingPresses();  // 別の役は待たせた C の MATCH・LISTEN を捨てる
        processorRef.selectReferenceVisualSlot (3);
        if (processorRef.selectReferenceRef()) return;
        const auto latest = processorRef.referenceAuditionSnapshot();
        const auto& slot = latest.referenceSelection ? *latest.referenceSelection : latest;
        keepWaitingPresses (latest, 3, waits);
        sayReferenceAnswer (latest, hypha::reference_ui::notice::answeredPress (latest, 3, hypha::reference_ui::notice::roleUnavailable (3, slotStep (slot, latest.transportPlaying, &latest), slot.matchFailure, rejectionCodeOf (slot))));
    };
    referenceView.onSelectSong = [this] (const juce::String& id)
    {
        if (! processorRef.selectReferenceSong (id)) { showRefusal ("Song unchanged. Choose again"); return; }
        KirinObservatoryFrame frame {};
        const bool available = processorRef.pollObservatoryFrame (frame);
        refreshReferenceAudition (frame, available);
    };
    referenceView.onSelectSongSet = [this] (const juce::String& id)
    { if (! processorRef.selectReferenceSongSet (id)) showRefusal ("Set unchanged. Choose again"); };
    // B・C の流し方（B と C で 1 つ、state に保存）と FOLLOW A の手のずらし。切り替えても鳴らし始めない。すぐ描き直す。
    const auto refreshNow = [this]
    { KirinObservatoryFrame frame {}; const bool available = processorRef.pollObservatoryFrame (frame); refreshReferenceAudition (frame, available); };
    referenceView.onSetFollowA = [this, refreshNow] (bool follow) { processorRef.setReferenceFollowA (follow); refreshNow(); };
    referenceView.onNudgeFollow = [this, refreshNow] (int slot, double seconds)
    { if (! processorRef.nudgeReferenceFollow (slot, seconds)) showRefusal ("Choose FOLLOW A to move the song against A"); refreshNow(); };
    referenceView.onResetFollow = [this, refreshNow] (int slot) { processorRef.resetReferenceFollow (slot); refreshNow(); };
    // C の MATCH をもう一度。合わせられないときは理由を言う（R-28）。
    referenceView.onMatch = [this]
    {
        using Result = hypha::reference_audition::RematchResult;
        referenceRematchUntil = 0.0;
        switch (processorRef.rematchReferenceCheck())
        {
            case Result::matched: break;
            case Result::notPlaying: showRefusal ("C is not playing. Press C to play it matched."); break;
            case Result::original: showRefusal ("This Check plays at its original level."); break;
            case Result::peakMatch: showRefusal ("This Check matches True Peak when C starts. Press A, then C."); break;
            case Result::sourceLevelUnavailable: showRefusal ("C needs a level. Measure its source in Kirin OS"); break;
            case Result::levelUnavailable:  // 断らずに待たせ、A がたまったら合わせる（2026-10-31）。期限は置かない
                referenceRematchUntil = nowSecs();  // 待っている印（押した時刻。期限ではない）
                referenceRematchNextAt = nowSecs() + 1.0;
                referenceRematchKey = referenceRematchTarget();
                referenceRematchQuiet = false;
                showRefusal ("MATCH waits until A has played the Cue length (up to 30 s).");
                break;
        }
    };
}

// The meters tell the song at their 0; its plate opens the same choices as B and C, without leaving the meter.
// Only the choice moves while A sounds. While B or C sounds, or waits to, the choice goes on as that press would.
void KirinHyphaEditor::showMeterReferenceMenu()
{
    using hypha::i18n::tr;
    if (refusedByBlind()) return;
    const auto runtime = processorRef.referenceAuditionSnapshot();
    if (runtime.blindPhase != hypha::reference_audition::BlindPhase::inactive) return;
    const auto* zero = hypha::lu_needle::zeroRole (runtime);
    const bool zeroIsC = zero != nullptr && zero == runtime.checkSelection.get();
    const auto sounding = [] (const hypha::reference_audition::Snapshot& now)
    { return hypha::reference_audition::soundingMenuSlot (now); };
    const bool heard = sounding (runtime) != 0;
    using Choice = std::function<void (KirinHyphaEditor&)>;
    const auto choices = std::make_shared<std::vector<Choice>>();
    const auto add = [choices] (juce::PopupMenu& to, const juce::String& text, bool ticked, Choice choice)
    {
        choices->push_back (std::move (choice));
        to.addItem (static_cast<int> (choices->size()), text, true, ticked);
    };
    const auto again = [] (KirinHyphaEditor& editor)
    {
        KirinObservatoryFrame frame {};
        const bool available = editor.processorRef.pollObservatoryFrame (frame);
        editor.refreshReferenceAudition (frame, available);
    };
    // The answer is for the song that was listed: one that is gone by then changes nothing and says so.
    const auto songOfB = [again, sounding, restore = runtime.referenceRestoreEpoch]
        (const juce::String& setId, const juce::String& songId) -> Choice
    {
        return [again, sounding, restore, setId, songId] (KirinHyphaEditor& editor)
        {
            const auto now = editor.processorRef.referenceAuditionSnapshot();
            if (now.referenceRestoreEpoch != restore)
            { editor.showRefusal ("Song unchanged. Choose again"); return; }
            const bool listed = std::any_of (now.songSets.begin(), now.songSets.end(), [&] (const auto& set)
            {
                return set.id == setId && std::any_of (set.songs.begin(), set.songs.end(), [&] (const auto& song) { return song.id == songId; });
            });
            if (! listed) { editor.showRefusal ("Song unchanged. Choose again"); return; }
            const int slot = sounding (now);
            if (now.selectedSongSetId != setId) editor.referenceView.onSelectSongSet (setId);
            editor.referenceView.onSelectSong (songId);
            const auto chosen = editor.processorRef.referenceAuditionSnapshot();
            if (chosen.selectedSongSetId != setId || chosen.selectedSongId != songId) return; // it was refused and said so
            if (slot == 2) editor.referenceView.onSelectRef(); // C sounds: the choice is B, as pressing B
            else editor.processorRef.selectReferenceVisualSlot (3);
            again (editor);
        };
    };
    juce::PopupMenu menu;
    menu.setLookAndFeel (&hypha::kirin_popup::appearance());
    menu.addSectionHeader (tr (heard ? "Song at 0 (what you hear follows)" : "Song at 0 (what you hear stays)"));
    for (const bool chosen : { true, false })
        for (const auto& set : runtime.songSets)
        {
            if ((set.id == runtime.selectedSongSetId) != chosen) continue;
            juce::PopupMenu songs;
            songs.setLookAndFeel (&hypha::kirin_popup::appearance());
            if (chosen) menu.addSectionHeader ("B  " + set.name);
            for (const auto& song : set.songs)
                add (chosen ? menu : songs, song.label, chosen && ! zeroIsC && song.id == runtime.selectedSongId, songOfB (set.id, song.id));
            if (chosen && set.songs.empty()) menu.addItem (-1, tr ("No song in this set"), false);
            if (! chosen)
            {
                const auto name = "B  " + set.name;
                const auto label = set.songs.empty() ? tr ("No song in this set") + ": " + name : name;
                menu.addSubMenu (label, songs, ! set.songs.empty());
            }
        }
    if (const auto* check = runtime.checkSelection.get(); check != nullptr && check->candidateId.isNotEmpty())
    {
        menu.addSeparator();
        add (menu, "C  " + check->candidateName, zeroIsC,
             [again, sounding, restore = runtime.referenceRestoreEpoch,
              choice = hypha::reference_ui::CheckMenuChoice (*check)] (KirinHyphaEditor& editor)
        {
            using Result = hypha::reference_ui::CheckMenuChoice::Result;
            const auto now = editor.processorRef.referenceAuditionSnapshot();
            if (now.referenceRestoreEpoch != restore)
            { editor.showRefusal ("Song unchanged. Choose again"); return; }
            const auto admission = choice.inspect (now.checkSelection.get());
            if (admission != Result::current)
            {
                editor.showRefusal (admission == Result::missing ? "This song is not in the library."
                                                                : "Song unchanged. Choose again");
                return;
            }
            // Use the ordinary C action, including the stopped-transport queue and its existing admission.
            if (sounding (now) == 3) editor.referenceView.onSelectC();
            else { editor.dropReferenceAfterTail(); editor.processorRef.selectReferenceVisualSlot (2); }
            again (editor);
        });
    }
    menu.addSeparator();
    add (menu, tr ("Open REFERENCE"), false, [] (KirinHyphaEditor& editor)
    {
        if (editor.observatoryView.hybridVuVisible()) editor.observatoryView.requestHybridVuToggle(); // the meter would cover the page
        editor.requestObservatoryDomain (hypha::observatory::Domain::reference);
    });
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    menu.showMenuAsync (hypha::kirin_popup::options (observatoryView.lu().referenceControl(), *this, getWidth()),
                        [safe, choices] (int result)
    {
        if (safe == nullptr || result < 1 || result > static_cast<int> (choices->size()) || safe->refusedByBlind()) return;
        (*choices)[static_cast<size_t> (result - 1)] (*safe);
    });
}

bool KirinHyphaEditor::ensureReferenceRoom()
{
    if (getWidth() >= 900 && getHeight() >= 600) return true;  // 広い窓は縮めない
    updateResizeLimits();
    const auto size = sizeConstrainer.allowedSize ({ 900, 600 });
    // The shared Blind screen also lays out SOURCE, REVEAL and END at the minimum size.
    if ((size.width < 900 || size.height < 600) && getWidth() >= 300 && getHeight() >= 200) return true;
    // 広げた大きさは REF の頁の物。利用者の大きさとして保存せず、頁を離れたら元へ戻す。
    if (referenceReturnSize.isOrigin())
    {
        referenceReturnSize = { getWidth(), getHeight() };
        referenceReturnOnBlindEnd = referenceBlindSeen = false;
    }
    referenceHeldSize = { size.width, size.height };
    setSize (size.width, size.height);
    if (getWidth() >= 300 && getHeight() >= 200) return true;
    returnToHeldSize (referenceReturnSize);
    showRefusal ("This display cannot fit the Reference controls. Move the window to a larger display.");
    return false;
}

void KirinHyphaEditor::applyReferenceRoles (hypha::reference_ui::State& state,
                                            const hypha::reference_audition::Snapshot& runtime)
{
    const auto& slot = runtime.referenceSelection ? *runtime.referenceSelection : runtime;
    state.referenceReady = processorRef.heartbeatLive() && runtime.referenceReady;
    const auto& version = runtime.versionSelection ? *runtime.versionSelection : runtime;
    state.changeNotes = version.changeNotes;
    const auto& check = runtime.checkSelection ? *runtime.checkSelection : runtime;
    const auto& audibleRole = runtime.audibleComparisonSlot == 1 ? version : runtime.audibleComparisonSlot == 3 ? slot : check;
    // 聴いている役の合わせ方（追従か固定か）。Blind には追従を持ち込まない。
    state.tracking = runtime.bSelected && runtime.blindPhase == hypha::reference_audition::BlindPhase::inactive
        ? audibleRole.tracking : hypha::reference_audition::TrackingState::none;
    state.referenceArmable = runtime.referenceArmable;
    // Kirin OS の準備の状態（曲の選択の ID の最後が候補の ID）。
    const auto preparationOf = [&runtime] (const juce::String& selectionId) {
        return runtime.libraryPreparation != nullptr
            ? runtime.libraryPreparation->find (selectionId.fromLastOccurrenceOf ("/", false, false))
            : hypha::reference_audition::RuntimeSongPreparation {};
    };
    const auto count = juce::String (static_cast<int> (runtime.songSets.size()));
    bool selectedSongMissing = false;
    state.songInOtherSet = hypha::reference_ui::songKeptFromAnotherSet (runtime.songSets, runtime.selectedSongSetId, runtime.selectedSongId);
    for (const auto& set : runtime.songSets)
    {
        state.songSets.push_back ({ set.id, set.name + "   " + juce::String (set.rank) + " / " + count });
        if (set.id == runtime.selectedSongSetId)
            for (size_t index = 0; index < set.songs.size(); ++index)
            {
                const auto& song = set.songs[index];
                const bool missing = index < set.facts.size() && set.facts[index].sourceMissing;
                selectedSongMissing = selectedSongMissing || (missing && song.id == runtime.selectedSongId);
                state.songs.push_back ({ song.id, song.label });
                hypha::reference_ui::SongFact fact;
                fact.sourceMissing = missing;
                fact.prepared = ! song.requiresPreparation;
                fact.preparation = preparationOf (song.id);
                // The list of loaded songs is made now and then; what the role knows of its own song is known now.
                const bool refused = hypha::reference_ui::publishedSongRefused (runtime.referenceSelection.get(), song.id);
                fact.loaded = ! refused && std::find (runtime.preloadedSongs.begin(), runtime.preloadedSongs.end(), song.id) != runtime.preloadedSongs.end();
                if (index < set.facts.size())
                {
                    const auto& source = set.facts[index];
                    if (source.sourceMissing)
                    {
                        fact.prepared = false;
                        hypha::reference_ui::markSourceMissing (fact.preparation);
                    }
                    fact.lufsI = source.lufsI;
                    fact.loudnessOffsetLu = source.playbackLoudnessOffsetLu;
                    hypha::reference_ui::setSongBands (fact, source.spectrumCentersHz, source.spectrumMedianDb, source.sampleRateHz);
                    fact.part = source.part;
                    fact.partStartSeconds = source.partStartSeconds;
                    fact.partEndSeconds = source.partEndSeconds;
                }
                state.songFacts.push_back (std::move (fact));
            }
    }
    state.songSetId = runtime.selectedSongSetId;
    state.songId = runtime.selectedSongId;
    state.audibleSongId = runtime.audibleSongId;
    state.songSetsIssue = runtime.songSetsIssue;
    // Kirin OS の項目を外したら、どれをなぜ外したかと直し方を一度だけ知らせる（R-28：Kirin OS で選んだものが黙って
    // 消えない）。名前で言えない形の違い（sets.json の一部）は更新を勧める。全部を読めないときは B の画面の状態の行が言う。
    const auto skipped = hypha::reference_ui::notice::librarySkipped (runtime.librarySkipped);
    const auto issue = skipped.isNotEmpty() ? skipped
        : runtime.songSetsIssue.isNotEmpty() && ! runtime.songSets.empty() ? juce::String ("Some Kirin OS sets were not read. Update Kirin OS and Hypha.")
        : juce::String();
    if (issue.isNotEmpty() && referenceSetsIssueShown != issue) showToast (issue);
    // B の画面の状態の行でも言い続ける（2026-11-11：知らせは一度だけで、B の画面には何も残らなかった）。
    state.publicationIssue = slot.publicationIssue.isNotEmpty() ? rejectedStatus (slot.publicationIssue) : skipped;
    // 読み直しに成功したら、欠けを知らせた一時の板も消す。
    if (issue.isEmpty() && referenceSetsIssueShown.isNotEmpty()) feedbackStrip.faults.resolved (hypha::fault::Id::library);
    referenceSetsIssueShown = issue;
    state.referenceStep = referenceStep (runtime, slot, state.aAvailable);
    state.referenceRejectionCode = runtime.libraryReceived ? rejectionCodeOf (slot) : juce::String {};
    // 同じ定義・同じ区間・同じ音量で比べる値（A の窓は観測スレッド、C の Cue の値は C の役から）。
    const auto& checkRole = runtime.checkSelection ? *runtime.checkSelection : runtime;
    if (runtime.visualTimeline) state.aKirin = runtime.visualTimeline->aKirin;
    state.cueKirin = checkRole.cueSpectrum;
    state.sourceSampleRateHz = checkRole.sourceSampleRateHz;
    state.cueMeasurement = checkRole.detailedMeasurement;
    state.cuePart = checkRole.cuePart;
    state.cueLoudness = checkRole.cueLevelAvailable ? checkRole.cueIntegratedLoudness : std::numeric_limits<double>::quiet_NaN();
    state.cueLoudnessOffsetLu = checkRole.sourceLoudnessOffsetLu;  // 曲全体の値で比べるときも同じ音を鳴らす
    // Cue の値がまだ無い（Kirin OS が区間をまだ測っていない）あいだは、MATCH と同じく C の曲全体の値で比べる。ただし
    // 曲全体のスペクトルが A の窓と同じ定義になる曲（区切りが 100 ms）だけ（ReferenceWholeSongSpectrum.h）。どちらの
    // ときも状態の行が理由と直し方を言う。4 帯域は曲全体には無いので「—」。
    using hypha::reference_audition::WholeSongSpectrum;
    state.cueSubstitute = hypha::reference_ui::CueSubstitute::none;
    if (! state.cueKirin && checkRole.detailedMeasurement && std::isfinite (checkRole.sourceIntegratedLoudness))
    {
        if (auto window = hypha::reference_audition::wholeSongWindow (*checkRole.detailedMeasurement))
        {
            state.cueKirin = std::move (window);
            state.cueLoudness = checkRole.sourceIntegratedLoudness;
            state.cueSubstitute = hypha::reference_ui::CueSubstitute::wholeSong;
        }
        else if (hypha::reference_audition::wholeSongSpectrum (*checkRole.detailedMeasurement) == WholeSongSpectrum::differentDefinition)
            state.cueSubstitute = hypha::reference_ui::CueSubstitute::noSpectrum;
    }
    if (! state.cueKirin && checkRole.cueRateMismatch)
        state.cueSubstitute = hypha::reference_ui::CueSubstitute::cueRateMismatch;
    if (! state.cueKirin && checkRole.lengthRemeasured)
        state.cueSubstitute = hypha::reference_ui::CueSubstitute::lengthDiffers;
    state.cueStartSeconds = checkRole.cueStartSeconds;
    state.cueEndSeconds = checkRole.cueEndSeconds;
    state.sourceDurationSeconds = checkRole.sourceDurationSeconds;
    // C の SONG：比べる値を A FROM START と C の曲全体の範囲にする（無ければ CUE のまま理由を言う。HyphaReferenceCueSummary.h）。
    hypha::reference_ui::applySongComparison (state, runtime.visualTimeline ? runtime.visualTimeline->aSong.get() : nullptr,
                                              checkRole.songSpectrum, checkRole.songIntegratedLoudness);
    state.cueLoops = ! runtime.followA && (checkRole.cueLoops || checkRole.cueWraps);  // FOLLOW A は Cue を繰り返さない
    state.referenceWraps = runtime.referenceSelection != nullptr && runtime.referenceSelection->cueWraps;
    state.followA = runtime.followA;
    state.followOffsetSeconds = runtime.comparisonSlot == 2 || runtime.comparisonSlot == 3 ? runtime.followOffsetSeconds : 0.0;
    state.wholeSongLoudness = runtime.comparisonSlot == 2 || runtime.comparisonSlot == 3 ? runtime.sourceIntegratedLoudness
                                                                                         : std::numeric_limits<double>::quiet_NaN();
    state.audibleFollowOffsetSeconds = runtime.audibleComparisonSlot == 2 || runtime.audibleComparisonSlot == 3
        ? audibleRole.followOffsetSeconds : 0.0;  // 鳴っている役（B・C）のずらし
    const auto* pageRole = runtime.comparisonSlot == 1 ? runtime.versionSelection.get()
        : runtime.comparisonSlot == 3 ? runtime.referenceSelection.get() : runtime.checkSelection.get();
    state.publicationReturn = pageRole != nullptr ? pageRole->publicationReturn : 0;
    state.cuePlayheadSeconds = runtime.comparisonSlot == 2 ? runtime.cuePlayheadSeconds : std::numeric_limits<double>::quiet_NaN();
    const auto aWindow = processorRef.referenceWindowLoudness (runtime.comparisonSlot);
    state.aWindowLoudness = aWindow.loudness;
    state.aWindowBlocks = aWindow.blocks;
    state.aWindowNeededBlocks = aWindow.neededBlocks;
    armCheckRematch (runtime, checkRole);
    state.matchProvisional = referenceRematchQuiet && referenceRematchUntil > 0.0;
    rankCheckSets (state, checkRole.checkSetRanks);
    // V の自動特定（Reference を開いているあいだ、どの画面でも 3 秒ごと）。Kirin OS の「同じ曲」以上で一致率の
    // 最も高い Version に AUTO の印を付け、V を選んでいなければ（または AUTO の選んだものより明らかに合えば）
    // V の選択だけを替える（鳴っている B・C は止めない。V が鳴っている・待っているあいだは替えない）。
    // 利用者が選んだ Version は替えない。印も選択と同じ決まりで動かす（近い Version の間で行を行き来しない）。
    const auto nowMs = juce::Time::getMillisecondCounterHiRes();
    if (nowMs >= referenceIdentifyAtMs)
    {
        referenceVersionIdentity = processorRef.identifyReferenceVersion();
        referenceIdentifyAtMs = nowMs + 3000.0;
        // A V press waiting for the A/B tail is a V that waits: AUTO keeps its Version (as above).
        if (const auto next = referenceAutoChooser.next (referenceVersionIdentity, runtime.selectedVersionId, runtime.versionAuto);
            next.isNotEmpty() && afterTail.action != hypha::live_compare_ui::AfterTail::referenceV)
            processorRef.selectReferenceVersion (next, true);
        if (const auto next = referenceAutoMark.next (referenceVersionIdentity, referenceAutoMarkId, true); next.isNotEmpty())
            referenceAutoMarkId = next;
    }
    if (std::none_of (state.versions.begin(), state.versions.end(),
                      [this] (const auto& option) { return option.id == referenceAutoMarkId; }))
        referenceAutoMarkId.clear();
    hypha::reference_ui::arrangeVersionRows (state.versions, state.versionId, referenceAutoMarkId);
    hypha::reference_ui::markVersionRows (state.versions, referenceAutoMarkId, runtime.adoptedVersions.get());
    // 待っている役（押した後の待ちがあればその役、無ければ見ている役）の待ちが上限を超えたら、状態の行で
    // 「できない」と理由・直し方を出す。
    const bool pendingWaiting = state.pendingAudition.waiting();
    const int watchedSlot = pendingWaiting ? state.pendingAudition.slot : runtime.comparisonSlot;
    const auto watchedStep = watchedSlot == 1 ? state.versionStep : watchedSlot == 3 ? state.referenceStep : state.checkStep;
    state.rolePreparation = runtime.comparisonSlot == 3 ? preparationOf (runtime.selectedSongId)
                          : runtime.comparisonSlot == 2 ? preparationOf (check.candidateId)
                          : hypha::reference_audition::RuntimeSongPreparation {};
    // 選んだ B の曲の音源が無い：状態の行も一覧と同じく「見つからない」と Kirin OS での直し方を言う（2026-10-18）。
    if (runtime.comparisonSlot == 3 && selectedSongMissing)
        hypha::reference_ui::markSourceMissing (state.rolePreparation);
    const bool measuringA = pendingWaiting && state.pendingAudition.stage == hypha::reference_audition::PendingAuditionView::Stage::level;
    const bool pressWaits = pendingWaiting && state.pendingAudition.stage != hypha::reference_audition::PendingAuditionView::Stage::play;
    if (watchedSlot == 2 && ! state.checkGuideRequested && state.audibleComparisonSlot != 2)
    { referencePreparationWatch = {}; state.preparationOverdue.clear(); }
    else state.preparationOverdue = referencePreparationWatch.observe (
        watchedSlot, watchedStep, measuringA, state.osOnline, state.transportPlaying, juce::Time::getMillisecondCounterHiRes() / 1000.0,
        pressWaits, state.pendingAudition.waitingOutsideVersion(), state.pendingAudition.intentId);
    // B の曲は Kirin OS の Preset ではないので、Preset を開く・表示を準備する・Genre を編集する操作は出さない
    // （直し方は曲の側から）。
    if (runtime.comparisonSlot == 3) { state.actionText.clear(); state.action = {}; }
    applyReferenceLowerA (state, runtime);  // 上限超えの承認（B の画面でも出す）と、下げている量
}

// 待たせた C の MATCH が向く先：鳴っている C（役）、その Check・Cue、選択の世代。どれかが変われば別の要求。
juce::String KirinHyphaEditor::referenceRematchTarget() const
{
    return hypha::reference_ui::rematchTarget (processorRef.referenceAuditionSnapshot());
}

// C は押したらすぐ今ある A で合わせて鳴る。A の直近が Cue の長さに足りなければ、たまり次第 1 度だけ黙って合わせ直す。
void KirinHyphaEditor::armCheckRematch (const hypha::reference_audition::Snapshot& runtime,
                                        const hypha::reference_audition::Snapshot& check)
{
    if (! runtime.bSelected || runtime.audibleComparisonSlot != 2 || ! processorRef.takeReferenceCheckAttempt (check.matchAttempt)) return;
    if (runtime.followA) return;  // FOLLOW A は押した時の MATCH で固定（黙って合わせ直さない）
    if (referenceRematchUntil > 0.0 || check.comparisonMode != "loudness_match") return;
    if (std::isfinite (processorRef.referenceWindowLoudness (2).loudness)) return;  // 窓の値で合わせてある
    referenceRematchUntil = nowSecs();  // 待っている印（期限ではない）
    referenceRematchNextAt = nowSecs() + 1.0;
    referenceRematchKey = referenceRematchTarget();
    referenceRematchQuiet = true;
}

// 待たせた C の MATCH を 1 秒ごとに読み直す。合えば黙って（状態の行が言う）、上限超えは押したときと同じ承認、
// C を止めた・替えたら捨てる。期限は置かない：C は今の gain で鳴り続け、A がたまった時に当てる（押し直させない）。
void KirinHyphaEditor::serviceReferenceRematch()
{
    if (referenceRematchUntil <= 0.0 || nowSecs() < referenceRematchNextAt) return;
    referenceRematchNextAt = nowSecs() + 1.0;
    // Target first: a MATCH for another C never changes a gain.
    if (referenceRematchTarget() != referenceRematchKey) { referenceRematchUntil = 0.0; return; }
    using hypha::reference_ui::RematchWait;
    const auto result = processorRef.rematchReferenceCheck();
    if (hypha::reference_ui::rematchWait (result) != RematchWait::wait)
    {
        if (! referenceRematchQuiet && result == hypha::reference_audition::RematchResult::sourceLevelUnavailable)
            showRefusal ("C needs a level. Measure its source in Kirin OS");
        referenceRematchUntil = 0.0;
    }
}

// 押した所で言う答え。横の断り（鳴っている音はそのまま）なら、その答えが続く間だけの知らせにする。
void KirinHyphaEditor::sayReferenceAnswer (const hypha::reference_audition::Snapshot& latest, const juce::String& english)
{
    refusedAsideShown = latest.refusedAside;
    refusedMainShown.reset();
    if (refusedAsideShown.slot == 0 && latest.pendingAudition.answersRefusal()) refusedMainShown = latest.pendingAudition;
    showRefusal (english);
    refusedAsideNotice = refusedAsideShown.slot != 0 || refusedMainShown ? refusalShown : juce::String();
}

// 鳴っている役の状態の行はそのまま、断りは足元で 1 回言う。断りが終わったら、残っているその知らせだけを下げる。
void KirinHyphaEditor::followRefusedAside (const hypha::reference_audition::Snapshot& latest)
{
    const auto& now = latest.refusedAside;
    if (hypha::reference_ui::newRefusedAside (refusedAsideShown, now))
    {
        showRefusal (hypha::reference_ui::refusedAsideText (now));
        refusedAsideNotice = refusalShown;
        refusedMainShown.reset();
    }
    else if (refusedAsideNotice.isNotEmpty() && ! hypha::reference_ui::refusalAnswerStands (
                 refusedMainShown.value_or (now), refusedMainShown.has_value(), now, latest.pendingAudition))
    {
        if (refusalShown == refusedAsideNotice) endRefusal();
        refusedAsideNotice.clear();
        refusedMainShown.reset();
    }
    refusedAsideShown = now;
}

KirinHyphaEditor::WaitingPresses KirinHyphaEditor::takeWaitingPresses()
{
    WaitingPresses waits { referenceRematchUntil, liveCompareStartAfterReturnUntil, afterTail };
    referenceRematchUntil = liveCompareStartAfterReturnUntil = 0.0;
    afterTail = {};
    return waits;
}

void KirinHyphaEditor::keepWaitingPresses (const hypha::reference_audition::Snapshot& latest, int slot, WaitingPresses waits)
{
    if (! hypha::reference_ui::pressRefused (latest.refusedAside, latest.pendingAudition, slot)) return;
    referenceRematchUntil = waits.rematch;
    liveCompareStartAfterReturnUntil = waits.listen;
    afterTail = std::move (waits.tail);
}
#endif
