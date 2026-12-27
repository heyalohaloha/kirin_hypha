// APP waiting with the DAW stopped or the app quiet: what ends it and what does not.
// Real command state and the shared owner decisions; no helper, tap, WASAPI or window.
#include "../src/app_compare/PostAppWaitPolicy.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include <cstdio>

namespace app = hypha::app_compare;
using Action = app::PostAppAction;
using Event = app::PostHelperLifecycle::Event;
using Reason = app::PostHelperLifecycle::Reason;
using Phase = app::PostAppSnapshot::Phase;
using Commands = app::PostHelperRefCommands;
using End = app::WinCaptureEnd;
using Clock = app::PostAppResumeChoice<int>::Clock;
using namespace std::chrono_literals;

namespace
{
int failures = 0;
#define expect(value) do { if (! (value)) { std::printf ("line %d: %s\n", __LINE__, #value); ++failures; } } while (false)

constexpr auto verified = app::PostHelperBundleAdmission::verified;
constexpr auto consent = Commands::CaptureAdmission::userPermitted;
constexpr Commands::SourceEvidence chosen { 42, 7, 1, true, true };

struct Waiting
{
    Commands commands;
    std::uint64_t epoch = 0;
    void start()
    {
        commands.request (Action::choose, ++epoch, verified);
        commands.observe (epoch, Event::helloVerified);
        commands.observeChoice (epoch, chosen);
        commands.request (Action::start, epoch, verified);
    }
    void arm() { commands.observeCaptureReady (epoch, chosen, consent, true); }
    app::PostAppSnapshot view (bool hostLive) const { return commands.snapshot (true, hostLive, hostLive ? epoch : 0); }
};

// The Windows owner's order: judge the ended capture, retire, fence, reopen.
struct Windows : Waiting
{
    app::PostAppResumeChoice<int> resume;
    Clock::time_point now = Clock::now();
    bool reading = true, twoMix = true, heard = false;
    std::uint64_t hostFormat = 5, boundEpoch = 0;
    void ended (End end)
    {
        if (end == End::timeout)
        {
            if (app::winTimeoutKeepsChoice (end, reading, twoMix))
            {
                boundEpoch = epoch;
                resume.keep (chosen.pid, { hostFormat, epoch }, heard, now);
            }
            commands.observe (epoch, Event::timedOut);
        }
        else commands.observeCaptureEnded (epoch, chosen, end == End::sourceExited
            ? Commands::CaptureEnding::sourceExited : Commands::CaptureEnding::stoppedOrUnknown);
        commands.observe (epoch, Event::quiescent);
    }
    void press (Action action)
    {
        if (action != Action::listenA && action != Action::listenApp) resume.forget();
        commands.request (action, epoch, verified);
    }
    bool waited() { now += app::PostAppResumeChoice<int>::spacing; return tick(); }
    bool tick()
    {
        if (! commands.idle() || ! resume.take (now, { hostFormat, boundEpoch })) return false;
        start();
        return true;
    }
};

void windowsDawStoppedThenAppSound()
{
    Windows w;
    w.start();
    w.arm();
    w.ended (End::timeout); // the app went quiet with the DAW stopped
    auto view = w.view (false);
    expect (view.reason == Reason::deadline && w.resume.pending());
    app::winShowKeptChoice (view);
    expect (view.reason == Reason::none && view.phase == Phase::opening); // never "choose again"
    expect (! w.tick() && w.resume.pending()); // the first retry waits a second too
    expect (w.waited() && w.epoch == 2);
    view = w.view (false);
    expect (view.phase == Phase::matching && view.reason == Reason::none && view.selectedPid == chosen.pid
            && view.pendingReturnEpoch == 0);
    w.arm(); // its sound arrives: the new capture is admitted
    expect (w.view (false).phase == Phase::matching);
}

void windowsDawPlayback()
{
    Windows w;
    w.start();
    w.ended (End::timeout);
    expect (w.waited());
    w.arm();
    expect (w.commands.observeAudioOutput (w.epoch, true).result == app::PostAppRequestResult::accepted);
    expect (w.view (true).phase == Phase::listening && w.view (true).selectedPid == chosen.pid);
}

void windowsAppClosedAndOtherEndings()
{
    for (auto end : { End::sourceExited, End::unavailable, End::outputInvalidated, End::denied })
    {
        Windows w;
        w.start();
        w.ended (end);
        expect (! w.resume.pending() && ! w.tick());
    }
    expect (! app::winTimeoutKeepsChoice (End::timeout, false, true)); // nothing was ever opened
    expect (! app::winTimeoutKeepsChoice (End::timeout, true, false)); // TRACK
}

void windowsCancel()
{
    for (auto action : { Action::stop, Action::returnToA, Action::change, Action::choose })
    {
        Windows w;
        w.start();
        w.ended (End::timeout);
        w.press (action);
        expect (! w.resume.pending() && ! w.tick());
    }
    Windows w;
    w.start();
    w.ended (End::timeout);
    w.press (Action::listenA); // DAW side only: the choice stays
    expect (w.waited());
    w.press (Action::stop); // cancel after it reopened
    w.commands.observe (w.epoch, Event::quiescent);
    expect (! w.tick() && w.view (false).reason == Reason::stopped);
    // Another timeout straight away waits out the spacing: no tight reopen loop.
    w.start();
    w.ended (End::timeout);
    expect (! w.tick() && w.resume.pending());
    expect (w.waited());

    // A DAW re-prepare while waiting, or an APP that was already heard, ends it.
    Windows again;
    again.start();
    again.ended (End::timeout);
    ++again.hostFormat;
    expect (! again.waited() && ! again.resume.pending());
    Windows listened;
    listened.start();
    listened.heard = true;
    listened.ended (End::timeout);
    expect (! listened.resume.pending() && ! listened.waited());
    Windows other;
    other.start();
    other.ended (End::timeout);
    ++other.boundEpoch; // another selection
    expect (! other.waited() && ! other.resume.pending());
}

void macDawStoppedAndAppQuiet()
{
    const auto t0 = Clock::now();
    const auto later = t0 + 10min;
    expect (! app::macNativeStartExpired (false, false, 0, later, t0, t0)); // quiet app: wait
    expect (app::macNativeStartExpired (false, false, 3, later, t0, t0));   // half a receipt
    expect (app::macNativeStartExpired (true, false, 9, later, t0, t0));    // never armed
    expect (! app::macNativeStartExpired (true, true, 9, later, t0, t0));
    Waiting w;
    w.start();
    expect (! app::macHostSilenceEndsComparison (false, w.commands.listening())); // preparing
    w.arm();
    expect (! app::macHostSilenceEndsComparison (false, w.commands.listening())); // armed, unheard
    expect (w.view (false).phase == Phase::matching && w.view (false).selectedPid == chosen.pid);
}

void macDawPlayback()
{
    Waiting w;
    w.start();
    w.arm();
    expect (w.commands.observeAudioOutput (w.epoch, true).result == app::PostAppRequestResult::accepted);
    expect (w.view (true).phase == Phase::listening);
    expect (! app::macHostSilenceEndsComparison (true, true));
    expect (app::macHostSilenceEndsComparison (false, true)); // once audible: as before
}

void macAppClosedAndCancel()
{
    Waiting closed;
    closed.start();
    closed.commands.observe (closed.epoch, Event::sourceClosed);
    closed.commands.observe (closed.epoch, Event::quiescent);
    expect (closed.view (false).reason == Reason::closed && closed.view (false).selectedPid == 0);
    for (auto action : { Action::stop, Action::returnToA })
    {
        Waiting w;
        w.start();
        expect (w.commands.request (action, w.epoch, verified).result == app::PostAppRequestResult::accepted);
        w.commands.observe (w.epoch, Event::quiescent);
        expect (w.view (false).phase == Phase::idle && w.view (false).selectedPid == 0);
    }
}
}

int main()
{
    windowsDawStoppedThenAppSound();
    windowsDawPlayback();
    windowsAppClosedAndOtherEndings();
    windowsCancel();
    macDawStoppedAndAppQuiet();
    macDawPlayback();
    macAppClosedAndCancel();
    std::printf (failures ? "%d failures\n" : "APP wait and resume passed\n", failures);
    return failures ? 1 : 0;
}
