#pragma once
#include "AppMatchPresentation.h"
#include <cmath>
#include <utility>

namespace hypha::app_compare
{
// The editor already has these independent observations. Missing qualified
// input is not proof that transport is stopped, or that audio is digital zero.
constexpr const char* dawMatchInputKey (DawPlaybackView transport, bool input,
                                         unsigned completedWindows) noexcept
{
    if (input || completedWindows >= matchWindowTicks) return nullptr;
    if (transport == DawPlaybackView::stopped) return "Play the DAW";
    if (transport == DawPlaybackView::unknown) return "Check DAW playback and input";
    return completedWindows == 0 ? "No DAW audio detected for matching" : "Try a clearer DAW passage";
}

// Which side has to act for the match to go on. The title, the DAW button and the compare menu all ask here, so
// they never name different sides. The DAW is seen on its own, block by block, whether or not the app sounds;
// a silent app is named first, also when both are silent during DAW playback.
enum class MatchAsk { none, app, daw, both };
constexpr MatchAsk matchAsk (bool needApp, bool needDaw, DawPlaybackView transport) noexcept
{
    if (needApp && needDaw)
        return transport == DawPlaybackView::stopped ? MatchAsk::both
             : transport == DawPlaybackView::unknown ? MatchAsk::daw : MatchAsk::app;
    return needApp ? MatchAsk::app : needDaw ? MatchAsk::daw : MatchAsk::none;
}
// The same facts for everyone who asks: a side whose windows are all collected has nothing left to play until the first
// match is complete; matching again needs both sides to sound. A result that was not accepted is tried again with
// whatever sounds next (PostAppMatch.h), so then one side is enough; a rematch ends only while the App sounds. While the
// DAW does not run the plug-in nothing can be collected from either side, so the DAW is the one to start.
constexpr MatchAsk matchAsk (const PostAppSnapshot& s, DawPlaybackView transport) noexcept
{
    if (s.rematchWaitsForDaw) return MatchAsk::daw; // the one next step of a waiting rematch
    const bool live = s.hostLive && ! s.awaitingAOutput;
    const bool app = live && s.appSignal, daw = live && s.dawSignal && ! s.dawRejected;
    const bool retry = s.appTicks >= matchWindowTicks && s.dawTicks >= matchWindowTicks;
    const bool needApp = ! app && (s.matchPercent >= 100 || s.appTicks < matchWindowTicks || (retry && (! daw || s.rematchMeasuring)));
    const bool needDaw = ! daw && (s.matchPercent >= 100 || s.dawTicks < matchWindowTicks || (retry && ! app && ! s.rematchMeasuring));
    if (! live && (needApp || needDaw))
        return needApp && transport == DawPlaybackView::stopped ? MatchAsk::both : MatchAsk::daw;
    return matchAsk (needApp, needDaw, transport);
}
constexpr bool asksDaw (MatchAsk ask) noexcept { return ask == MatchAsk::daw || ask == MatchAsk::both; }
constexpr bool asksApp (MatchAsk ask) noexcept { return ask == MatchAsk::app || ask == MatchAsk::both; }

// The rows of the match page: what is finished, and what is next. A side that is asked to play is never ticked off.
struct MatchRows { bool appDone = false, dawDone = false, appNext = false, dawNext = false; };
constexpr MatchRows matchRows (const PostAppSnapshot& s, DawPlaybackView transport) noexcept
{
    if (s.phase != PostAppSnapshot::Phase::matching) return {};
    const auto ask = matchAsk (s, transport);
    const bool live = s.hostLive && ! s.awaitingAOutput, counting = live && ! s.matchPaused && s.matchPercent < 100;
    return { counting && s.appTicks >= matchWindowTicks && ! asksApp (ask),
             counting && s.dawTicks >= matchWindowTicks && ! asksDaw (ask), live && asksApp (ask), asksDaw (ask) };
}

// The match is collecting right now: the same question as the title, the rows and the menu, so the progress marks
// never wait for a side that nobody is asked to play.
constexpr bool matchAdvancing (const PostAppSnapshot& s, DawPlaybackView transport) noexcept
{
    return s.phase == PostAppSnapshot::Phase::matching && ! s.matchPaused && s.matchPercent < 100
        && s.hostLive && ! s.awaitingAOutput && matchAsk (s, transport) == MatchAsk::none;
}
// Nobody has to act: what the running match still collects.
constexpr const char* matchRunningKey (const PostAppSnapshot& s) noexcept
{
    const auto left = [&s] (unsigned first, unsigned again)
    { return s.rematchMeasuring ? again < matchWindowTicks : s.matchPercent >= 100 || first < matchWindowTicks; };
    const bool app = left (s.appTicks, s.rematchAppTicks), daw = left (s.dawTicks, s.rematchDawTicks);
    if (app && daw) return "The level match is still running. Keep both playing.";
    if (app) return "The level match is still running. Keep the app playing.";
    if (daw) return "The level match is still running. Keep the DAW playing.";
    return "The level match is still running.";
}
// The one next step of a rematch that waits for the DAW. A DAW that runs without sound that counts is not a stopped one.
constexpr const char* rematchWaitKey (DawPlaybackView transport) noexcept
{ return transport == DawPlaybackView::playing ? "Try a clearer DAW passage." : "Play the DAW to continue matching."; }

// What to play. A running match goes on by itself: its menu item cannot be chosen, so it is not named.
constexpr const char* matchAskKey (MatchAsk ask, bool running) noexcept
{
    switch (ask)
    {
        case MatchAsk::both: return running ? "Play the DAW and the app to continue matching." : "Play the DAW and the app, then match levels.";
        case MatchAsk::app:  return running ? "Play the app to continue matching." : "Play the app, then match levels.";
        case MatchAsk::daw:  return running ? "Play the DAW to continue matching." : "Play the DAW, then match levels.";
        case MatchAsk::none: break;
    }
    return nullptr;
}

// Beside the App that goes on playing: what the open press still needs, or that it is being measured.
constexpr const char* rematchStepKey (const PostAppSnapshot& s, DawPlaybackView transport) noexcept
{
    if (s.rematchWaitsForDaw) return rematchWaitKey (transport);
    if (! s.rematchMeasuring && ! s.rematchQueued) return nullptr;
    if (const auto* play = matchAskKey (matchAsk (s, transport), true)) return play;
    if (! presentsAudibleApp (s)) return "Playback continues at the current level while both sources are measured.";
    return "The app keeps playing at its present level while both are measured.";
}

// A paused match goes on only with the APP button: what is missing comes first, then that press. The page and the
// button's description both say this; for a silent app: what to check, the press that goes on and the other choice.
constexpr const char* pausedLineKey (MatchAsk ask, DawPlaybackView transport, unsigned dawWindows) noexcept
{
    switch (ask)
    {
        case MatchAsk::both: return "Play the DAW and the app, then press %1 to restart matching";
        case MatchAsk::app:  return "Check app playback and volume, then press %1. Or choose another app from Compare menu.";
        case MatchAsk::daw:
            if (transport == DawPlaybackView::stopped) return "Play the DAW, then press %1 to restart matching";
            if (transport == DawPlaybackView::unknown) return "Check DAW playback and input, then press %1 to restart matching";
            return dawWindows == 0 || dawWindows >= matchWindowTicks ? "No DAW audio detected. Once it sounds, press %1 to restart matching"
                                                                     : "Try a clearer DAW passage, then press %1 to restart matching";
        case MatchAsk::none: break;
    }
    return "Press %1 to restart matching";
}
// The menu's reason under its own greyed item, for the same paused match. %1 is the APP button's own name.
constexpr const char* pausedMenuKey (MatchAsk ask) noexcept
{
    switch (ask)
    {
        case MatchAsk::both: return "Play the DAW and the app, then press %1 to restart matching.";
        case MatchAsk::app:  return "Play the app, then press %1 to restart matching.";
        case MatchAsk::daw:  return "Play the DAW, then press %1 to restart matching.";
        case MatchAsk::none: break;
    }
    return "Press %1 to restart matching.";
}

constexpr const char* matchingWaitKey (MatchAsk ask, const char* daw) noexcept
{
    switch (ask)
    {
        case MatchAsk::both: return "Play the DAW and %1";
        case MatchAsk::app:  return "No audio from %1";
        case MatchAsk::daw:  return daw;
        case MatchAsk::none: break;
    }
    return nullptr;
}

// What the DAW row says while no DAW sound arrives: the transport and the sound are two facts.
constexpr const char* dawWithoutSoundKey (DawPlaybackView transport) noexcept
{ return transport == DawPlaybackView::playing ? "Playing, no sound" : "Input unconfirmed"; }

// Windows only: with ASIO in the DAW, other apps can make no sound at all (seen with Studio Pro on
// Realtek ASIO; other DAWs and devices are unchecked, so "can"). Null elsewhere.
constexpr const char* appSilentAsioKey (bool largeFace) noexcept
{
   #if JUCE_WINDOWS
    return largeFace
        ? "Check playback and volume. With ASIO as the DAW's audio device, other apps can go silent. Windows Audio lets them through."
        : "With ASIO as the DAW's audio device, other apps can go silent. Switching to Windows Audio lets them through.";
   #else
    return (void) largeFace, nullptr;
   #endif
}

// An output that has not returned does not state what the host transport is doing.
constexpr const char* waitingForDawOutputKey (DawPlaybackView transport) noexcept
{
    if (transport == DawPlaybackView::stopped) return "Start DAW playback.";
    if (transport == DawPlaybackView::playing) return "Waiting for DAW output";
    return "Check DAW playback and output";
}

// Editor-only history. Neither notification may start matching, supply a
// measurement, or approve a route. No old choice is inferred by its name.
class AppMatchStatusCopy
{
public:
    using Snapshot = PostAppSnapshot;

    void rematchRequested (const Snapshot& s, std::uint64_t generation, std::int64_t pid) noexcept
    {
        if (generation == generation_ && pid == pid_ && generation == s.generation && pid == s.selectedPid
            && s.matchPercent == 100 && ! showsAppReturnPending (s))
        {
            pending = Pending::rematchRequest; // the standing amount stays until new pairs replace it
        }
    }

    void observe (const Snapshot& s) noexcept
    {
        using Phase = Snapshot::Phase;
        if (!s.twoMix || s.generation == 0 || s.selectedPid <= 1 || s.phase == Phase::idle
            || s.phase == Phase::hidden || s.phase == Phase::unavailable || s.phase == Phase::recovering)
        {
            *this = {};
            return;
        }
        if (generation_ != s.generation || pid_ != s.selectedPid)
        {
            *this = {};
            generation_ = s.generation;
            pid_ = s.selectedPid;
        }
        if (showsAppReturnPending (s) || s.matchPaused)
        {
            // Left for the DAW, perhaps just as a measurement ended. Nothing says so until the way back is confirmed.
            if (s.matchPaused || pending == Pending::initialReady) pending = Pending::none;
            left = pending != Pending::none;
            if (s.matchPaused) completed = Completed::unknown; // that match is gone: the next one is measured from the start
            // Left for the DAW, the match stands and is this comparison's: its amount is only not said meanwhile.
            if (s.matchPaused || s.matchPercent != 100) amountConfirmed = false;
            return;
        }
        // Then the press itself says what became of it: matched, or given up (100% is then the match before it).
        if (std::exchange (left, false) && pending != Pending::initialMeasuring && s.matchPercent == 100)
            pending = s.rematchFinished ? Pending::rematchMeasuring : Pending::none;
        // What became of the press is said by the press itself, never guessed from a percentage read a moment earlier.
        if (pending == Pending::rematchRequest && s.rematchCancelled) pending = Pending::none;
        else if (pending == Pending::rematchRequest && s.rematchFinished) pending = Pending::rematchMeasuring; // unseen here
        if (s.phase == Phase::ready && s.matchPercent == 0 && s.originalWindowTicksPerSource == 0
            && completed == Completed::unknown && pending == Pending::none)
            pending = Pending::initialReady;
        if (s.phase == Phase::matching && s.matchPercent < 100)
        {
            amountConfirmed = false;
            // The choice and the start are one step in the product, so the page may first look while it is measured.
            if (pending == Pending::initialReady || (pending == Pending::none && completed == Completed::unknown
                    && ! s.rematchMeasuring && ! s.rematchFinished))
                pending = Pending::initialMeasuring;
            else if (pending == Pending::rematchRequest) pending = Pending::rematchMeasuring;
            return;
        }
        if ((s.phase != Phase::matching && s.phase != Phase::listening) || s.matchPercent != 100
            || !s.hostLive || !s.initialAppGainKnown || s.originalWindowTicksPerSource != matchWindowTicks)
            return;
        if (pending == Pending::initialMeasuring) completed = Completed::initial;
        else if (pending == Pending::rematchMeasuring) completed = Completed::rematch;
        else return;
        pending = Pending::none;
        amountConfirmed = true;
    }

    struct Amount { const char* key {}, *compactKey {}; float db {}; bool signedGain {}; };
    Amount currentAmount (const Snapshot& s, const AppProtectionDisplay& protection = {}) const noexcept
    {
        // An accepted rematch or a different selection invalidates the number even
        // if this editor still has an earlier 100% snapshot. It cannot restore sound.
        if (! amountConfirmed || pending != Pending::none || generation_ != s.generation || pid_ != s.selectedPid
            || matchDisplay (s) != MatchDisplay::current || protection.levelKey != nullptr
            || s.replacementFailure != decltype (s.replacementFailure)::none
            || ! std::isfinite (s.initialAppGainDb) || ! std::isfinite (s.matchShortfallDb)
            || s.matchShortfallDb < 0.f)
            return {};
        if (s.matchShortfallDb > 0.5f) return { "Still %1 dB short", "Still %1 dB short", s.matchShortfallDb, false };
        return completed == Completed::rematch ? Amount { "Levels rematched: %1 dB", "Rematched %1 dB", s.initialAppGainDb, true }
                                               : Amount { "Level matched: %1 dB", "Matched %1 dB", s.initialAppGainDb, true };
    }

    const char* completedKey() const noexcept
    {
        // This is a completed-result label, not a prompt to begin the first match.
        if (completed == Completed::rematch) return "Level rematch complete";
        return "Level match complete";
    }

private:
    enum class Pending { none, initialReady, initialMeasuring, rematchRequest, rematchMeasuring };
    enum class Completed { unknown, initial, rematch };
    std::uint64_t generation_ = 0;
    std::int64_t pid_ = 0;
    Pending pending = Pending::none;
    Completed completed = Completed::unknown;
    bool amountConfirmed = false, left = false;
};
}
