#include "HyphaDisplayNumber.h"
#include "HyphaVersionBlindScreen.h"

namespace hypha::reference_ui
{
namespace
{
// 何を確かめているかと、終わらないときの次の一手。どちらがどれか・大きさ・Version の名は言わない。
constexpr auto checkingSources = "Checking the two sources. If this does not finish, press END and check the files in Kirin OS.";
}
blind_ui::Screen versionBlindScreen (const State& state)
{
    blind_ui::Screen screen;
    const bool revealed = state.blindPhase == BlindPhase::revealed;
    const bool active = state.blindPhase == BlindPhase::active;
    const bool bypassed = state.playbackWait == PlaybackWait::postBypassed;
    const auto bypassReason = juce::String::fromUTF8 (u8"POST BYPASSED — ENABLE POST TO COMPARE");
    const bool bothHeard = state.blindStimulusOneHeard && state.blindStimulusTwoHeard;
    screen.title = revealed ? "BLIND RESULT" : "VERSION BLIND";
    if (state.blindPhase == BlindPhase::invalidated)
        screen.instruction = "Blind stopped; A plays";
    else if (state.versionMediaWaiting)
        screen.instruction = checkingSources;
    else if ((state.versionBlindArmed || active) && bypassed)
        screen.instruction = bypassReason;
    else if (active && state.blindPaused)
        screen.instruction = "Play the DAW to continue";
    else if ((state.versionBlindArmed || active) && state.playbackWait == PlaybackWait::postNotReporting)
        screen.instruction = "POST pending. Check DAW playback";
    else if (state.versionBlindArmed && state.versionStep == SourceStep::outsideVersion)
        screen.instruction = state.audibleComparisonSlot == 0 ? "Play within the song; A plays" : "PLAY WITHIN THE SONG";
    else if (state.versionBlindArmed && state.transportPlaying && state.audibleComparisonSlot != 0)
        screen.instruction = "Preparing the sources";
    else if (state.blindPhase == BlindPhase::starting)
        screen.instruction = state.transportPlaying ? "Preparing the sources; A plays" : "Play the DAW to begin";
    else if (revealed)
        screen.instruction = "Sources revealed; keep comparing";
    else if (active && state.blindOutsideSong)
        screen.instruction = "Play within the song; A plays";
    else if (active)
        screen.instruction = bothHeard ? "Reveal the sources when ready" : "Try both sources while playing";
    // A を下げて始めた Blind は、下げた量・理由・終了で戻ることを言う（PRE/POST Blind と同じ文）。
    screen.detail = state.versionBlindArmed ? juce::String ("END cancels waiting")
        : state.blindRequiredAAttenuationDb > 0.05 ? "Lowered " + hypha::display_number::fixedAscii (state.blindRequiredAAttenuationDb, 1) + " dB to avoid clipping; END restores it"
        : juce::String ("END returns to A");
    const juce::String compared = state.separateComparisons ? "V" : "B";
    screen.sourceOne = revealed ? "1: " + (state.blindOneIsComparison ? compared : juce::String ("A")) : juce::String ("SOURCE 1");
    screen.sourceTwo = revealed ? "2: " + (state.blindOneIsComparison ? juce::String ("A") : compared) : juce::String ("SOURCE 2");
    screen.sourcesShown = active || revealed;
    // The same rows as LIVE BLIND stay free, so both BLIND screens place the same state the same way.
    if (active || revealed) blind_ui::keepStoppedGuidanceRows (screen);
    // Only while the trial runs; a stopped Blind keeps the generic refusal (a request it kept is not a switch).
    screen.sourceReason = ! (active || revealed) ? juce::String()
                        : state.versionMediaWaiting ? juce::String (checkingSources)
                        : bypassed ? bypassReason
                        : state.blindPaused ? juce::String ("Play the DAW to continue")
                        : state.pendingBlindStimulus != 0 ? juce::String ("Switching the source") : juce::String();
    screen.sourceOneEnabled = ! bypassed && ! state.blindPaused && state.pendingBlindStimulus != 1;
    screen.sourceTwoEnabled = ! bypassed && ! state.blindPaused && state.pendingBlindStimulus != 2;
    screen.audible = state.activeBlindStimulus;
    screen.revealShown = active;
    if (state.versionMediaWaiting) screen.revealReason = checkingSources;
    screen.revealEnabled = bothHeard && !state.versionMediaWaiting && !state.blindOutsideSong;
    screen.endTitle = state.versionBlindArmed ? "Cancel the pending Blind Compare."
                                              : "End Blind Compare and return to live A.";
    return screen;
}

blind_ui::Screen versionBlindScreen (const State& state, const VersionBlindNotice& notice)
{
    auto screen = versionBlindScreen (state);
    if (notice.shown())
    {
        screen.guidanceShown = true;
        screen.cause = notice.cause;
        screen.recovery = notice.recovery;
    }
    return screen;
}

void wireVersionBlindScreen (blind_ui::ScreenComponent& view, VersionBlindActions actions,
                             std::function<void (const VersionBlindNotice&)> notify)
{
    const auto report = [notify] (bool done, const char* cause, const char* recovery)
    {
        if (notify) notify (done ? VersionBlindNotice {} : VersionBlindNotice { cause, recovery });
    };
    view.onSelect = [select = actions.select, report] (int stimulus)
    {
        report (select && select (stimulus), "The source did not switch", "Keep the DAW playing and press it again");
    };
    view.onReveal = [reveal = actions.reveal, report]
    {
        report (reveal && reveal(), "Both sources are not heard yet", "Listen to SOURCE 1 and SOURCE 2, then reveal");
    };
    view.onEnd = [end = actions.end, notify]
    {
        if (notify) notify ({});
        if (end) end();
    };
}
}
