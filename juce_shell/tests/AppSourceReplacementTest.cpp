// "Choose another app" on Mac beside a running comparison: real command state and audio
// route, with a stand-in for the private child. No helper, permission, tap or window.
#include "../src/app_compare/PostHelperSourceReplacement.h"
#include "../src/app_compare/AppMatchPresentation.h"
#include "AppCompareRefFixture.h"
#include <atomic>
#include <cstdio>
#include <optional>

namespace app = hypha::app_compare;
namespace f = hypha::tests::app_ref;
using Action = app::PostAppAction;
using Event = app::PostHelperLifecycle::Event;
using Reason = app::PostHelperLifecycle::Reason;
using Phase = app::PostAppSnapshot::Phase;
using Commands = app::PostHelperRefCommands;

namespace
{
int failures = 0;
#define expect(value) do { if (! (value)) { std::printf ("line %d: %s\n", __LINE__, #value); ++failures; } } while (false)

constexpr auto verified = app::PostHelperBundleAdmission::verified;
const Commands::SourceEvidence oldApp { 42, 7, 1, true, true }, newApp { 91, 8, 2, true, true };
std::atomic<int> children { 0 };

struct Child
{
    enum class Choice { idle, confirmed, cancelled, retired };
    explicit Child (std::uint64_t e) : epoch (e) { ++children; }
    ~Child() { --children; }
    const std::uint64_t epoch;
    Choice next = Choice::idle;
    int foregroundRequests = 0;
    void requestPickerForeground() { ++foregroundRequests; }
    bool presented = true;
    bool pickerPresentationReported() const noexcept { return presented; }
    bool authenticated = true, sourceCurrent = true, retiring = false, exited = true;
    bool controlSessionAuthenticated (std::uint64_t e) const { return authenticated && ! retiring && e == epoch; }
    Choice pollAlongsideChoice() { const auto now = next; if (next == Choice::confirmed) next = Choice::retired; return now; }
    bool chosenSourceCurrent() const { return sourceCurrent; }
    void retire (app::RefOutput&) { retiring = true; }
    bool pollRetired() const { return retiring && exited; }
    std::optional<Commands::Decision> publishAuthenticatedChooser (Commands& owner)
    { return owner.observe (epoch, Event::helloVerified); }
    bool adoptChoice (Commands& owner)
    { return owner.observeChoice (epoch, newApp).result == app::PostAppRequestResult::accepted; }
};
using Replacement = app::PostHelperSourceReplacement<Child>;

// The product owner's side of the dispatch interface, holding the one kept child.
struct Rig
{
    app::RefOutput route;
    Commands commands;
    std::unique_ptr<Child> child;
    Child* second = nullptr; // the child most recently launched alongside
    std::atomic<int> launches { 0 };
    std::shared_future<void> gate;
    Replacement::Clock::time_point now = Replacement::Clock::now();
    std::uint64_t epoch = f::epoch;
    unsigned sequence = 0;
    int starts = 0;
    Replacement replacement { route, [this] (std::uint64_t next)
    {
        if (gate.valid()) gate.wait();
        auto made = std::make_unique<Child> (next);
        second = made.get();
        ++launches;
        return made;
    } };

    void disarmE (std::uint64_t e) { if (route.armedForIngress (e)) route.stop(); }
    bool scheduleRetire (std::uint64_t) { child->retire (route); return true; }
    bool scheduleLaunch (std::uint64_t) { return false; }
    bool publishChooserReady (std::uint64_t) { return true; }
    bool scheduleChosenSource (std::uint64_t) { ++starts; return true; }
    bool enableEForCurrentEpoch (std::uint64_t) { return true; }
    Child& adoptSession (std::unique_ptr<Child> next, std::uint64_t e) { epoch = e; child = std::move (next); return *child; }
    void startWhenReady()
    {
        const auto step = commands.request (Action::start, epoch, verified);
        (void) app::dispatchPostHelperEffect (*this, epoch, step.effect);
    }

    bool render()
    {
        float left[f::frames] {}, right[f::frames] {};
        float* pcm[] { left, right };
        // The App follows 5 ms late and fades in over another 5 ms.
        for (int warm = 0; warm < 12 && ! (left[0] > 0.f); ++warm)
        {
            std::fill_n (left, f::frames, 0.f); std::fill_n (right, f::frames, 0.f);
            ++sequence;
            if (! f::push (route, sequence, 1000) || ! route.render (pcm, 2, f::frames, 48000, 1000,
                    { true, false, false, false, false, 0 }, [] {})) return false;
        }
        return left[0] > 0.f && right[0] < 0.f;
    }
    bool prepare()
    {
        commands.request (Action::choose, epoch, verified);
        commands.observe (epoch, Event::helloVerified);
        commands.observeChoice (epoch, oldApp);
        commands.request (Action::start, epoch, verified);
        child = std::make_unique<Child> (epoch);
        return f::arm (route, 1000);
    }
    bool listen()
    {
        if (! prepare()) return false;
        commands.observeCaptureReady (epoch, oldApp, Commands::CaptureAdmission::userPermitted, true);
        route.select (true);
        if (! render()) return false;
        commands.observeAudioOutput (route.observedOutputEpoch(), true);
        return commands.listening();
    }
    // One press the way the product dispatch delivers it: true when the chooser consumed it.
    bool press (Action action, bool authenticated = true)
    { return replacement.intercept (action, commands, authenticated, std::max (epoch, replacement.epoch()) + 1, now); }
    // Turns until the launch thread has delivered and been read once.
    void settle()
    {
        replacement.waitForLaunch();
        replacement.service (now);
    }
    void turn()
    {
        replacement.service (now, std::max (epoch, replacement.epoch()) + 1);
        replacement.commit (commands, *this, epoch);
        if (child && child->retiring)
        {
            commands.observe (epoch, Event::quiescent);
            child.reset();
        }
        if (! child) replacement.adopt (commands, *this);
    }
    app::PostAppSnapshot view() const { return commands.snapshot (true, true, route.observedOutputEpoch()); }
};

struct Kept
{
    std::uint64_t generation, facts, output;
    std::int64_t pid;
    Phase phase;
    app::MatchDisplay match;
    bool app;
    static Kept of (const Rig& rig)
    {
        const auto v = rig.view();
        return { v.generation, rig.route.matchFactsRevision(), rig.route.observedOutputEpoch(), v.selectedPid,
                 v.phase, app::matchDisplay (v), rig.route.wantsApp() };
    }
    bool operator== (const Kept& o) const
    {
        return generation == o.generation && facts == o.facts && output == o.output && pid == o.pid
            && phase == o.phase && match == o.match && app == o.app;
    }
};

void cancelKeepsEverything()
{
    for (int how = 0; how < 4; ++how) // cancel, limit, lost child, vanished app
    {
        Rig rig;
        expect (rig.listen());
        const auto before = Kept::of (rig);
        expect (rig.press (Action::change));
        rig.settle();
        expect (rig.launches == 1 && children == 2 && Kept::of (rig) == before);
        if (how == 0) rig.second->next = Child::Choice::cancelled;
        if (how == 1) rig.now += Replacement::chooserLimit;
        if (how == 2) rig.second->next = Child::Choice::retired;
        if (how == 3) { rig.second->sourceCurrent = false; rig.second->next = Child::Choice::confirmed; }
        rig.turn();
        rig.turn();
        expect (! rig.replacement.occupied() && children == 1);
        expect (Kept::of (rig) == before && rig.render());
        const auto notice = rig.replacement.notice (rig.now);
        expect (notice == (how == 2 ? Reason::startFailure : how == 3 ? Reason::closed : Reason::none));
        expect (rig.replacement.notice (rig.now + Replacement::noticeTime) == Reason::none);
        expect (rig.press (Action::change)); // a later press opens a new one
        rig.settle();
    }
    expect (children == 0);
}

void confirmReplaces()
{
    Rig rig;
    expect (rig.listen());
    const auto oldEpoch = rig.epoch;
    expect (rig.press (Action::change));
    rig.settle();
    rig.second->next = Child::Choice::confirmed;
    rig.turn();
    rig.turn();
    const auto view = rig.view();
    expect (rig.epoch > oldEpoch && view.generation == rig.epoch && view.selectedPid == newApp.pid);
    expect (rig.starts == 1 && view.phase == Phase::matching && view.pendingReturnEpoch == 0);
    expect (rig.route.observedOutputEpoch() == 0 && ! rig.route.armedForIngress (oldEpoch));
    expect (! rig.replacement.occupied() && children == 1);
}

void previousEndsWhileChoosing()
{
    for (bool late : { false, true }) // the second child is still launching
    {
        Rig rig;
        std::promise<void> release;
        if (late) rig.gate = release.get_future().share();
        expect (rig.listen());
        expect (rig.press (Action::change));
        if (! late) rig.settle();
        rig.commands.observe (rig.epoch, Event::sourceClosed);
        rig.child->retire (rig.route);
        rig.turn();
        if (late)
        {
            expect (! rig.child && rig.commands.idle() && rig.replacement.offering() && rig.press (Action::choose));
            release.set_value();
            rig.settle();
            rig.turn();
        }
        expect (rig.child && children == 1 && ! rig.replacement.occupied());
        expect (rig.view().phase == Phase::choosing && rig.view().generation == rig.epoch && rig.epoch > f::epoch);
    }
}

void otherButtonsWhileChoosing()
{
    for (auto side : { Action::listenA, Action::listenApp, Action::start })
    {
        Rig rig;
        expect (rig.listen() && rig.press (Action::change));
        rig.settle();
        expect (! rig.press (side) && rig.replacement.offering());
        expect (rig.press (Action::change) && rig.press (Action::choose)); // pressed again
        expect (rig.launches == 1 && children == 2);
        expect (rig.second->foregroundRequests == 1);
        rig.second->authenticated = false;
        expect (rig.press (Action::change));
        expect (rig.second->foregroundRequests == 1);
        rig.second->authenticated = true;
    }
    for (auto ending : { Action::stop, Action::returnToA })
    {
        Rig rig;
        expect (rig.listen() && rig.press (Action::change));
        rig.settle();
        expect (! rig.press (ending));
        const auto step = rig.commands.request (ending, 0, verified);
        (void) app::dispatchPostHelperEffect (rig, rig.epoch, step.effect);
        rig.turn();
        rig.turn();
        expect (! rig.child && ! rig.replacement.occupied() && children == 0 && rig.commands.idle());
    }
}

void keepPreparingArmedOrPlaying()
{
    Rig preparing;
    expect (preparing.prepare() && preparing.press (Action::change) && preparing.replacement.occupied());
    if (preparing.replacement.occupied())
    {
        preparing.settle();
        preparing.second->next = Child::Choice::cancelled;
        preparing.turn();
        expect (preparing.commands.preparingCurrentSource (preparing.epoch));
    }
    Rig silent;
    expect (silent.listen() && silent.press (Action::change, false) && ! silent.replacement.occupied());
    Rig first;
    first.commands.request (Action::choose, first.epoch, verified);
    first.commands.observe (first.epoch, Event::helloVerified);
    expect (! first.press (Action::change) && ! first.replacement.occupied());
    first.commands.observeChoiceCancelled (first.epoch); // the first choice still ends on cancel
    expect (first.view().selectedPid == 0 && first.view().phase != Phase::choosing);

    app::PostAppSnapshot view;
    view.generation = 3;
    for (auto phase : { Phase::matching, Phase::listening })
    { view.phase = phase; expect (app::keepsComparisonDuringMacChoice (view)); }
    for (auto phase : { Phase::hidden, Phase::idle, Phase::choosing, Phase::ready, Phase::recovering, Phase::unavailable })
    { view.phase = phase; expect (! app::keepsComparisonDuringMacChoice (view)); }
}

void teardownCollectsBoth()
{
    for (bool late : { false, true })
    {
        std::promise<void> release;
        std::thread opener;
        {
            Rig rig;
            if (late) rig.gate = release.get_future().share();
            expect (rig.listen() && rig.press (Action::change));
            if (late) opener = std::thread ([&] { release.set_value(); });
            else rig.settle();
        }
        if (opener.joinable()) opener.join();
        expect (children == 0);
    }
}
}

int main()
{
    // Lost control witness is not authority to discard an existing comparison.
    { Rig rig; expect(rig.listen()); const auto before=Kept::of(rig);
      expect(rig.press(Action::change,false));expect(Kept::of(rig)==before);
      expect(rig.replacement.notice(rig.now)==Reason::appListFailed); }
    // A launched but unseen chooser cannot retire the comparison after three seconds.
    { Rig rig; expect(rig.listen() && rig.press(Action::change));rig.settle();
      const auto before=Kept::of(rig);rig.second->presented=false;
      rig.now+=std::chrono::seconds(3);rig.turn(); // first miss: nothing is said, it starts again
      expect(Kept::of(rig)==before);expect(rig.replacement.notice(rig.now)==Reason::none);
      rig.turn();rig.settle();
      expect(rig.launches==2 && children==2 && rig.replacement.offering() && Kept::of(rig)==before);
      rig.second->presented=false;rig.now+=std::chrono::seconds(3);rig.turn(); // second miss: told, no third
      expect(rig.replacement.notice(rig.now)==Reason::appListFailed);
      rig.turn();rig.turn();expect(rig.launches==2 && !rig.replacement.occupied() && Kept::of(rig)==before);
      expect(rig.press(Action::change));rig.settle();rig.second->presented=false; // a new press retries again
      rig.now+=std::chrono::seconds(3);rig.turn();expect(rig.replacement.notice(rig.now)==Reason::none);
      rig.turn();rig.settle();expect(rig.launches==4); }
    // Ending the comparison between the two attempts leaves nothing to start.
    { Rig rig; expect(rig.listen() && rig.press(Action::change));rig.settle();rig.second->presented=false;
      rig.second->exited=false;rig.now+=std::chrono::seconds(3);rig.turn();
      expect(!rig.press(Action::stop));rig.second->exited=true;rig.turn();rig.turn();
      expect(rig.launches==1 && !rig.replacement.occupied() && !rig.replacement.retrying()); }

    {
        Rig rig;
        std::promise<void> release;
        rig.gate = release.get_future().share();
        expect (rig.listen() && rig.press (Action::change));
        expect (!rig.press (Action::stop));
        const auto ending = rig.commands.request (Action::stop, 0, verified);
        app::dispatchPostHelperEffect (rig,rig.epoch,ending.effect);
        rig.turn();
        expect (!rig.child && rig.commands.idle() && rig.press (Action::choose) && rig.press (Action::choose));
        release.set_value();
        rig.settle();
        rig.turn();
        rig.settle();
        rig.turn();
        expect (rig.launches == 2 && rig.child && rig.view().phase == Phase::choosing);
    }
    cancelKeepsEverything();
    confirmReplaces();
    previousEndsWhileChoosing();
    otherButtonsWhileChoosing();
    keepPreparingArmedOrPlaying();
    teardownCollectsBoth();
    return failures == 0 ? 0 : 1;
}
