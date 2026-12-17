#pragma once
#include "AlignContextProductTest.h"
#include "EditorProductChecks.h"
#include "ReferenceValidationStorageSandbox.h"
#include <chrono>
#include <thread>

namespace hypha::tests::editor_product
{
struct RefreshBlind { using Type = void (KirinHyphaEditor::*)(); friend Type privateMember (RefreshBlind); };
template struct PrivateAccess<RefreshBlind, &KirinHyphaEditor::refreshLiveBlind>;
}
namespace aax_analysis_product
{
// Bounded receipts for either source include its actual half-second, the existing
// fade, and the service/receipt packet. Keep all existing PCM and REVEAL checks.
inline constexpr int blindReceiptChunks = 1 +
    (24000 + ChunkedPost::chunkFrames + ChunkedPost::fadeFrames + ChunkedPost::chunkFrames - 1)
        / ChunkedPost::chunkFrames;
inline void selectPreparedPair (ChunkedPost& chain, const char* why)
{
    auto due = std::chrono::steady_clock::now();
    const auto period = std::chrono::nanoseconds (ChunkedPost::chunkFrames * 1'000'000'000LL / 48000);
    for (int i = 0; i < 200; ++i)
    {
        chain.chunk();
        if (chain.post->setPairCandidate (chain.pre->instanceId(), {})) return;
        due += period;
        if (std::chrono::steady_clock::now() < due) std::this_thread::sleep_until (due);
    }
    require (false, why);
}

inline void restartingConfirmsNewContent (int channels)
{
    using namespace hypha::live_compare;
    for (bool blind : { false, true })
    {
        ChunkedPost chain (channels);
        chain.requireContentPosition = true;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select restart PRE");
        require (post.startLiveCompare() == StartResult::started, "first LISTEN starts");
        post.selectLiveComparePre (true);
        chain.until (90, [&] { return post.liveCompareStatus().preAudible; }, "first session confirms its content");
        const auto old = post.measureLiveCompareOffset();
        require (offsetCanVote (old), "first session has strong content evidence");
        post.finishLiveCompare();
        chain.until (30, [&] { const auto s = post.liveCompareStatus(); return !s.active && !s.finishing; }, "END finishes");
        chain.contentK += 1024; // only the audio delay changes; pair, format, owner and clock K stay the same
        require ((blind ? post.beginLiveBlind() : post.startLiveCompare()) == StartResult::started, "same pair restarts");
        if (!blind) post.selectLiveComparePre (true);
        for (int i = 0; i < 40; ++i) chain.chunk (false); // fresh clocks and PCM, no new content confirmation
        require (!post.liveCompareStatus().preAudible && post.liveCompareAlignPending(),
                 "a new session cannot use its predecessor's confirmation");
        LiveTimingFixtureAccess::publishMeasuredAlign (post, old);
        chain.chunk (false);
        require (!post.liveCompareStatus().preAudible, "an old in-flight estimate cannot authorize the restarted session");
        const auto current = post.measureLiveCompareOffset();
        require (offsetCanVote (current) && current.clockK == old.clockK, "content changed while clock K stayed fixed");
        chain.until (120, [&] {
            if (blind) post.serviceLiveBlind();
            return !post.liveCompareAlignPending();
        }, "the new content automatically completes confirmation");
        if (blind)
        {
            chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                         "the restarted trial separately completes its MATCH preparation");
            LiveTimingFixtureAccess::assignBlind (post, true);
            require (post.selectLiveBlind (1), "select the restarted trial's PRE");
        }
        chain.until (30, [&] { return post.liveCompareStatus().preAudible && post.liveCompareAlignFrames() == 2048; },
                     "only the newly confirmed position sounds");
        chain.clean ("END and restart never sound an old content position");
    }
}

inline void publicationKeepsConfirmedAudio (int channels)
{
    using namespace hypha::live_compare;
    for (bool blind : { false, true })
    for (bool zero : { false, true })
    {
        ChunkedPost chain (channels);
        chain.requireContentPosition = true;
        if (zero) chain.setDelay (512);
        auto& post = *chain.post;
        selectPreparedPair (chain, "select publication PRE");
        require ((blind ? post.beginLiveBlind() : post.startLiveCompare()) == StartResult::started, "publication session starts");
        if (blind)
        {
            chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                         "publication BLIND prepares real gains");
            LiveTimingFixtureAccess::assignBlind (post, true);
            require (post.selectLiveBlind (1), "select publication PRE anonymously");
        }
        else post.selectLiveComparePre (true);
        chain.until (90, [&] { return post.liveCompareStatus().preAudible && !post.liveCompareAlignPending(); },
                     "the published address is already confirmed and sounding");
        chain.run (4);
        const auto estimate = post.measureLiveCompareOffset();
        require (offsetCanVote (estimate), "publication has fresh strong content evidence");
        bool contended = false;
        publicationInterleave = [&] (std::int64_t) {
            contended = true;
            chain.chunk (false);
            require (post.liveCompareStatus().preAudible && !post.liveCompareStatus().preWaiting,
                     "a same-generation publication cannot replace confirmed PRE with POST");
        };
        duringAlignPublicationForTest = [] (std::int64_t value) { publicationInterleave (value); };
        // Zero is periodically republished by the service. For a nonzero correction the
        // fixture uses that same real publication slot, with the current measured context.
        LiveTimingFixtureAccess::publishMeasuredAlign (post, estimate);
        duringAlignPublicationForTest = nullptr;
        publicationInterleave = {};
        require (contended, "an actual callback crossed the incomplete publication");
        chain.clean ("every sample remains on the same confirmed source during publication");
    }
}

// INV-LC10: a confident late PRE never holds a BLIND trial on POST. Either source sounds at its
// clock position, both earn receipts and REVEAL, alignment stays ON, and past three seconds the
// notice names the chain delay with the same words for either assignment. RESULT tells the estimate.
inline void lateBlindSoundsAtItsClock (int channels)
{
    using namespace hypha::live_compare;
    hypha::blind_ui::Screen screens[2];
    for (bool firstPre : { false, true })
    {
        ChunkedPost chain (channels);
        auto& post = *chain.post;
        selectPreparedPair (chain, "select late-PRE BLIND");
        require (post.beginLiveBlind() == StartResult::started, "late-PRE BLIND starts with default ON");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                     "the same section prepares BLIND");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        require (post.selectLiveBlind (1), "select the first source");
        chain.setDelay (1024); // PRE would need unwritten future audio: it sounds at K and is told
        chain.run (190);
        const auto waited = post.liveBlindStatus();
        require (waited.contentHeld && waited.contentLagFrames == 512 && waited.prolongedWait
                 && waited.observation != RecoveryReason::preLate && !post.liveCompareAlignPending()
                 && post.liveCompareAlignFrames() == 0 && post.liveCompareAutoAlign(),
                 "a confirmed late PRE is told past three seconds; alignment stays ON and waits for nothing");
        require (post.liveCompareStatus().preAudible == firstPre && waited.trial.played == 1,
                 "the selected source sounds at its clock position and earns its receipt");
        auto& screen = screens[firstPre ? 1 : 0];
        screen = hypha::live_blind_ui::screenFor (waited, true, post.liveCompareStatus().postActual);
        require (screen.guidanceShown && !screen.alignOffShown && screen.recovery == hypha::live_compare_ui::chainDelayNotice()
                 && screen.cause == hypha::live_compare_ui::cause (RecoveryReason::preLate),
                 "the notice names the chain delay, not an output or ALIGN OFF");
        require (post.selectLiveBlind (2), "the second source stays selectable on the same material");
        chain.run (blindReceiptChunks);
        require (post.liveBlindStatus().trial.played == 3 && post.revealLiveBlind(),
                 "both actual sources and REVEAL without OFF, another section or a restart");
        require (post.liveBlindStatus().trial.firstPre == firstPre, "REVEAL confirms the true anonymous assignment");
        // REVEAL with the chain unchanged: the notice still stands, and RESULT states its amount after
        // the short POST that really stood in while the new clock mapping was checked.
        const auto standing = post.liveBlindStatus();
        const auto estimate = "Audio estimate: PRE may have been " + juce::String (512.0 * 1000.0 / 48000.0, 2) + " ms off";
        const auto expected = (standing.trial.usedPostFallback && standing.trial.fallbackForTiming
                                  && ! standing.trial.fallbackForCeiling
                              ? juce::String ("POST was used briefly when timing was unavailable / ") : juce::String()) + estimate;
        const auto atReveal = hypha::live_blind_ui::screenFor (standing, true, post.liveCompareStatus().postActual);
        require (standing.contentHeld && standing.prolongedWait && !atReveal.guidanceShown && atReveal.instruction == expected,
                 "RESULT states the measured estimate while the notice is still up");
        chain.setDelay (512); // the chain is fixed: the notice ends and RESULT keeps what was estimated
        chain.until (200, [&] { const auto now = post.liveBlindStatus(); return !now.contentHeld && !now.prolongedWait; },
                     "a correct mapping ends the notice in the revealed trial");
        const auto told = hypha::live_blind_ui::screenFor (post.liveBlindStatus(), true, post.liveCompareStatus().postActual);
        require (told.instruction.endsWith (estimate) && (! standing.trial.usedPostFallback || told.instruction.contains (" / ")),
                 "RESULT keeps the disclosed substitute and the estimate after the notice ends");
        chain.clean ("a late PRE uses only proven clock addresses or exact POST");
    }
    require (screens[0] == screens[1], "the late-PRE notice reveals no anonymous assignment");
}

// Unconfirmable content never holds a trial on POST past the bounded wait: both sources sound at
// their clock positions, the trial earns its receipts and REVEAL, alignment stays ON, and no wait
// screen or ALIGN OFF tells the anonymous sources apart.
inline void waitingBlindResumesAtItsClock (int channels)
{
    using namespace hypha::live_compare;
    for (bool late : { false })
    {
        hypha::blind_ui::Screen screens[2];
        for (bool firstPre : { false, true })
        {
            ChunkedPost chain (channels);
            chain.unrelatedPost = !late;
            auto& post = *chain.post;
            selectPreparedPair (chain, "select timing-recovery PRE");
            require (post.beginLiveBlind() == StartResult::started, "timing-recovery BLIND starts with default ON");
            chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                         "the same section prepares BLIND");
            LiveTimingFixtureAccess::assignBlind (post, firstPre);
            require (post.selectLiveBlind (1), "select the first source");
            if (late) chain.setDelay (1024); // change the clock mapping before either source earns a receipt
            chain.run (190);
            const auto waited = post.liveBlindStatus();
            require (!waited.prolongedWait && waited.observation != RecoveryReason::preLate
                     && waited.observation != RecoveryReason::contentAmbiguous && !post.liveCompareAlignPending()
                     && post.liveCompareAlignFrames() == 0 && post.liveCompareAutoAlign(),
                     "the bounded wait ends without a notice and alignment stays ON");
            auto& screen = screens[firstPre ? 1 : 0];
            screen = hypha::live_blind_ui::screenFor (waited, true, post.liveCompareStatus().postActual);
            require (!screen.guidanceShown && !screen.alignOffShown && *hypha::live_compare_ui::blindRecovery (waited, false).instruction == 0,
                     "no wait screen, remedy or ALIGN OFF after the bounded wait");
            require (post.liveCompareStatus().preAudible == firstPre && waited.trial.played == 1,
                     "the selected source sounds at its clock position and earns its receipt");
            require (post.selectLiveBlind (2), "the second source stays selectable on the same material");
            chain.run (blindReceiptChunks);
            require (post.liveBlindStatus().trial.played == 3 && post.revealLiveBlind(),
                     "both actual sources and REVEAL without OFF, another section or a restart");
            require (post.liveBlindStatus().trial.firstPre == firstPre, "REVEAL confirms the true anonymous assignment");
            chain.clean ("the bounded wait still uses only proven clock addresses");
        }
        require (screens[0] == screens[1], "timing recovery reveals no anonymous assignment");
    }
}

// C16: both labels earned at the old position, then the host compensates
// a 479-frame insert added during playback. Do not reselect before trying REVEAL.
inline void blindHostPdcStepRequiresRelistening (int channels)
{
    using namespace hypha::live_compare;
    for (const auto firstPre : { false, true })
    {
        ChunkedPost chain (channels);
        chain.setDelay (0); chain.contentK = 0; chain.requireContentPosition = true;
        auto& post = *chain.post;
        selectPreparedPair (chain, "C16 pair prepares without inserted delay");
        require (post.beginLiveBlind() == StartResult::started, "C16 Blind starts");
        chain.until (400, [&] { return post.liveBlindStatus().stage == BlindStage::active; }, "C16 starts both sources");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        const auto hear = [&] (int source)
        {
            require (post.selectLiveBlind (source), "C16 select an anonymous source");
            chain.until (180, [&] { return (post.liveBlindStatus().trial.played & (1 << (source - 1))) != 0; },
                         "C16 requested source earns current-position credit");
        };
        hear (1); hear (2);
        const auto old = post.liveBlindStatus().trial;
        require (old.played == 3 && ! old.revealed, "C16 setup earns both labels before PDC changes");
        const auto oldClock = LiveTimingFixtureAccess::blindHostPosition (post);
        chain.setDelay (479); chain.contentK = 479;
        chain.until (90, [&] { return LiveTimingFixtureAccess::blindHostPosition (post) != oldClock; },
                     "C16 observes the new host mapping without a source press");
        const auto changed = post.liveBlindStatus();
        const auto screen = hypha::live_blind_ui::screenFor (changed, true, post.liveCompareStatus().postActual);
        require (changed.trial.needsRelisten && !screen.revealEnabled && screen.trialNotice.contains (hypha::live_compare_ui::unappliedNotice())
                 && ! post.revealLiveBlind(), "C16 both assignments share the notice and stale REVEAL is refused");
        chain.run (140);
        require (! post.revealLiveBlind(), "C16 settling alone does not re-earn both labels");
        hear (1);
        require (! post.revealLiveBlind(), "C16 only one explicitly reselected source cannot reveal");
        hear (2);
        require (post.liveBlindStatus().trial.epoch == old.epoch && post.revealLiveBlind(),
                 "C16 both current-position labels can reveal the original assignment");
        chain.clean ("C16 authorization must not change audio rendering or fades");
    }
}

inline void heardSourcesCanRevealDuringRecheck (int channels)
{
    using namespace hypha::live_compare;
    using hypha::tests::editor_product::RefreshBlind;
    for (bool late : { false, true })
    for (bool firstPre : { false, true })
    {
        ChunkedPost chain (channels);
        chain.requireContentPosition = true;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select heard-source PRE");
        require (post.beginLiveBlind() == StartResult::started, "heard-source BLIND starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                     "heard-source BLIND prepares actual gains");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        for (int source : { 1, 2 })
        {
            require (post.selectLiveBlind (source), "select each actual anonymous source");
            chain.until (90, [&] { return (post.liveBlindStatus().trial.played & (1 << (source - 1))) != 0; },
                         "each source earns its own audio receipt");
        }
        const auto heard = post.liveBlindStatus();
        const auto gain = post.liveCompareStatus().gain;
        require (heard.trial.played == 3 && !heard.trial.revealed, "REVEAL is earned before timing changes");
        chain.unrelatedPost = !late;
        if (late) chain.setDelay (1024);
        else LiveTimingFixtureAccess::prepareAlignmentForTest (post).readiness.recheck();
        chain.until (90, [&] { return post.liveCompareAlignPending(); }, "mapping or content starts a real recheck");
        require (!post.liveBlindStatus().prolongedWait, "the recheck is short");
        auto editor = std::unique_ptr<KirinHyphaEditor> (dynamic_cast<KirinHyphaEditor*> (post.createEditorIfNeeded()));
        require (editor != nullptr, "earned REVEAL uses the shipping editor");
        editor->setVisible (true);
        (editor.get()->*privateMember (RefreshBlind {}))();
        auto* reveal = dynamic_cast<juce::Button*> (hypha::tests::editor_product::find (*editor, "live-blind-reveal"));
        auto* end = hypha::tests::editor_product::find (*editor, "live-blind-end");
        require (reveal != nullptr && end != nullptr, "earned REVEAL and END exist");
        for (const auto language : { hypha::i18n::Language::english, hypha::i18n::Language::japanese })
        {
            hypha::i18n::ScopedLanguage localized (language);
            for (const auto width : { 300, 375, 450, 600, 900 })
            {
                editor->setSize (width, width * 2 / 3);
                (editor.get()->*privateMember (RefreshBlind {}))();
                require (reveal->isVisible() && reveal->isEnabled() != late && !reveal->getBounds().intersects (end->getBounds()),
                         "REVEAL is gated only by the changed mapping, in both languages and all sizes");
                if (!late) require (reveal->getParentComponent()->getComponentAt (reveal->getBounds().getCentre()) == reveal,
                                    "same-position recheck does not intercept REVEAL");
            }
        }
        reveal->onClick();
        const auto revealed = post.liveBlindStatus();
        require (revealed.trial.revealed != late && revealed.trial.epoch == heard.trial.epoch
                 && (late || (revealed.trial.played == 3 && revealed.trial.firstPre == firstPre))
                 && revealed.trial.selected == heard.trial.selected
                 && post.liveCompareStatus().gain == gain && post.liveCompareAutoAlign(),
                 "a stale click reveals nothing; either path keeps the choice, gains and alignment");
        require (post.liveCompareAlignPending() && !post.liveCompareStatus().preAudible,
                 "REVEAL grants no unconfirmed PRE output");
        if (late) chain.setDelay (-512);
        chain.unrelatedPost = false;
        chain.until (90, [&] { return !post.liveCompareAlignPending(); }, "comparison still recovers automatically");
        chain.clean ("earned REVEAL never authorizes an unconfirmed address");
        post.editorBeingDeleted (editor.get());
        editor.reset();
    }
}

// Pro Tools: PRE -> EQ -> a lookahead limiter (threshold -4 dB, ceiling -0.3 dBFS) -> POST, its
// delay compensated. A held chord leaves most of the spectrum nearly empty and the chain's noise
// fills it, so the content check confirms no position. LISTEN and BLIND wait at most one second of
// proven playback, then PRE sounds at its clock position, as with alignment off, and a short label
// says the delay was not measured (no wait, no recovery guidance). The same music without the
// chain, PRE early across an I/O insert, is still aligned.
inline void unconfirmableChainPlaysPreAtItsClock (int channels)
{
    using namespace hypha::live_compare;
    for (bool blind : { false, true })
    for (bool limited : { true, false })
    {
        ChunkedPost chain (channels);
        chain.chord = true;
        chain.limited = limited;
        chain.requireContentPosition = true;
        if (limited) chain.setDelay (512); // the host compensates the limiter: K is the content position
        auto& post = *chain.post;
        selectPreparedPair (chain, "select limiter-chain PRE");
        require ((blind ? post.beginLiveBlind() : post.startLiveCompare()) == StartResult::started, "limiter chain starts");
        if (blind)
        {
            chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                         "limiter-chain BLIND prepares from actual PCM");
            LiveTimingFixtureAccess::assignBlind (post, true);
            require (post.selectLiveBlind (1), "select the limiter-chain PRE anonymously");
        }
        else post.selectLiveComparePre (true);
        // The POST was just inserted: its first content check starts with this comparison.
        chain.until (60, [&] { return post.liveCompareStatus().preAudible; }, "PRE sounds within the bounded wait");
        const auto estimate = post.measureLiveCompareOffset();
        if (limited)
            require (estimate.windowReady && !offsetCanVote (estimate) && post.liveCompareAlignFrames() == 0,
                     "the limiter chain confirms no position and PRE plays at its clock position");
        else
            require (offsetCanVote (estimate) && post.liveCompareAlignFrames() == 1024,
                     "the same music without the chain still aligns an early PRE");
        chain.run (190);
        const auto status = post.liveCompareStatus();
        require (status.preAudible && !status.prolongedWait && !post.liveCompareAlignPending()
                 && status.observation != RecoveryReason::contentAmbiguous, "no wait and no notice after the bounded wait");
        require (status.contentUnmeasured == limited && post.liveBlindStatus().contentUnmeasured == limited,
                 "only the unconfirmed chain is labelled as not measured");
        if (blind)
        {
            require (*hypha::live_compare_ui::blindRecovery (post.liveBlindStatus(), false).instruction == 0,
                     "BLIND shows no timing notice");
            for (int source : { 2, 1 }) { require (post.selectLiveBlind (source), "switch the anonymous sources"); chain.run (blindReceiptChunks); }
            require (post.liveCompareStatus().preAudible && post.liveBlindStatus().trial.played == 3 && post.revealLiveBlind(),
                     "both sources sound and REVEAL is earned");
            require (!post.liveBlindStatus().trial.usedPostFallback, "RESULT names no POST substitute for PRE");
        }
        else require (*hypha::live_compare_ui::namedPresentation (status).instruction == 0, "LISTEN shows no timing notice");
        chain.clean ("every PRE sample is at its clock position or its confirmed alignment");
    }
}

// Pro Tools trace: a bass-heavy section through EQ3 and Maxim, BLIND begun just after POST was
// inserted, PRE chosen at once. Two thirds of the windows are narrow; after the chain they are no
// scaled copy, and those without a strong peak only fail to judge: no doubt, no broken votes,
// and the broadband windows between them confirm the unchanged address while PRE is chosen.
inline void narrowBassBlindPlaysPre (int channels)
{
    using namespace hypha::live_compare;
    ChunkedPost chain (channels);
    chain.bass = chain.limited = chain.requireContentPosition = true;
    chain.setDelay (512); // the host compensates the plug-ins: K is the content position
    auto& post = *chain.post;
    selectPreparedPair (chain, "select bass-chain PRE");
    require (post.beginLiveBlind() == StartResult::started, "bass-chain BLIND starts with alignment ON");
    int narrow = 0, votes = 0;
    chain.until (400, [&] {
        post.serviceLiveBlind();
        const auto e = post.measureLiveCompareOffset();
        narrow += e.windowReady && e.narrow; votes += offsetCanVote (e);
        require (post.liveCompareStatus().observation != RecoveryReason::contentAmbiguous, "narrow windows raise no doubt");
        return post.liveBlindStatus().stage == BlindStage::active; }, "bass-chain BLIND prepares");
    LiveTimingFixtureAccess::assignBlind (post, true);
    require (post.selectLiveBlind (1), "choose PRE at once");
    chain.until (60, [&] { return post.liveCompareStatus().preAudible; }, "PRE sounds right after the choice");
    for (int round = 0; round < 2; ++round)
    {
        if (round == 1)
        {
            chain.setDelay (1024); chain.contentK = 1024; // a new clock mapping, the same address
            chain.until (90, [&] { return post.liveCompareAlignPending(); }, "the new mapping is rechecked under chosen PRE");
        }
        chain.until (200, [&] {
            const auto e = post.measureLiveCompareOffset();
            narrow += e.windowReady && e.narrow; votes += offsetCanVote (e);
            require (post.liveCompareStatus().observation != RecoveryReason::contentAmbiguous, "narrow windows raise no doubt");
            return post.liveCompareStatus().preAudible && post.liveContentTimingObservation().settled; },
            "the broadband windows confirm the unchanged address while PRE is chosen");
        require (post.liveContentTimingObservation().lagFrames == 0 && post.liveCompareAlignFrames() == 0
                 && !post.liveCompareAlignPending() && !post.liveBlindStatus().prolongedWait,
                 "content confirms PRE at its clock position without a wait or notice");
        // RESULT tells the truth: nothing replaced PRE at the start; the recheck itself did.
        require (post.liveBlindStatus().trial.usedPostFallback == (round == 1), "RESULT names POST only where it played");
    }
    require (narrow > 0 && votes > 0, "the section really mixes narrow and broadband windows");
    for (int source : { 2, 1 }) { require (post.selectLiveBlind (source), "switch the anonymous sources"); chain.run (blindReceiptChunks); }
    require (post.liveBlindStatus().trial.played == 3 && post.revealLiveBlind(), "both sources sound and REVEAL is earned");
    chain.clean ("every PRE sample is the content position");
}

inline void verifyAlignSessions (int channels)
{
    ReferenceValidationStorageSandbox sandbox;
    hypha::tests::editor_product::ScopedChainTimingStorage preferences (sandbox.directory());
    restartingConfirmsNewContent (channels);
    publicationKeepsConfirmedAudio (channels);
    lateBlindSoundsAtItsClock (channels);
    waitingBlindResumesAtItsClock (channels);
    heardSourcesCanRevealDuringRecheck (channels);
    unconfirmableChainPlaysPreAtItsClock (channels);
}
// Exact periodic PCM has several possible addresses. Compare the checked waveform, and
// reject the first changed block at that address before it can sound. No timeout grants PRE.
inline void repeatedAudioKeepsComparisonMoving (int channels)
{
    using namespace hypha::live_compare;
    for (bool blind : { false, true })
    {
        ChunkedPost chain (channels);
        chain.tonal = true;
        chain.requireContentPosition = true;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select repeated-audio PRE");
        require ((blind ? post.beginLiveBlind() : post.startLiveCompare()) == StartResult::started,
                 "repeated audio starts through the real comparison entry");
        if (blind)
        {
            chain.until (400, [&] { return post.liveBlindStatus().stage == BlindStage::active; },
                         "periodic input prepares BLIND without OFF or a section change");
            LiveTimingFixtureAccess::assignBlind (post, true);
            require (post.selectLiveBlind (1), "select the periodic PRE source");
        }
        else post.selectLiveComparePre (true);
        chain.until (120, [&] { return post.liveCompareStatus().preAudible && !post.liveCompareAlignPending(); },
                     "periodic input permits checked comparison without an indefinite wait");
        require (post.liveCompareAutoAlign() && post.liveContentTimingObservation().verifySamples,
                 "periodic comparison keeps ON and requests a check of every block");
        chain.clean ("periodic output matches the independently known input position sample for sample");
        if (blind)
        {
            for (int source : { 1, 2 }) { require (post.selectLiveBlind (source), "select both periodic sources"); chain.run (12); }
            const auto trial = post.liveBlindStatus();
            require (trial.trial.played == 3, "both periodic sources earn real audio receipts");
            auto opposite = trial; opposite.trial.firstPre = !opposite.trial.firstPre;
            const auto a = hypha::live_blind_ui::screenFor (trial, true, post.liveCompareStatus().postActual, true);
            const auto b = hypha::live_blind_ui::screenFor (opposite, true, post.liveCompareStatus().postActual, true);
            require (a == b && a.detail == "Repeated audio: position checked each time", "the short notice never identifies an anonymous source");
            require (post.selectLiveBlind (1), "keep PRE selected before the pattern changes");
            chain.run (12);
        }
        const auto held = chain.withheld;
        chain.tonal = false;
        chain.chunk (false); // no non-RT re-estimate: the renderer itself must catch this block
        require (!post.liveCompareStatus().preAudible && chain.withheld > held,
                 "the first nonmatching block is exact POST before a new estimate exists");
        chain.until (120, [&] { return post.liveCompareStatus().preAudible && post.liveCompareAlignFrames() == 1024; },
                     "fresh unique PCM resumes the retained selection automatically");
        chain.clean ("no unchecked sample escapes through a fade or a BLIND source");
    }
}

}
