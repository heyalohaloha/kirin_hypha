#pragma once
// A finished AUTO survives the user's own SIGNAL plan. In REAPER, releasing the lock
// of a plan taken from a result emptied the list. The view then refused every later
// snapshot of that plan: no plan, no reason, nothing to press, for ever.
#include "LiveTimingFixtureAccess.h"
#include "../src/HyphaObservatoryView.h"

struct AutoListKeptRig
{
    using View = hypha::observatory::View;
    std::unique_ptr<Processor> post = std::make_unique<Processor> (Processor::Role::Post);
    std::unique_ptr<View> view = std::make_unique<View> (hypha::observatory::Role::post);
    static constexpr std::uint64_t run = 71;

    static hypha::measure_face::SignalSelection plan (std::uint64_t id, const char* family)
    {
        using namespace hypha::measure_face;
        SignalSelection s;
        s.plan = id; s.sampleRate = 48000; s.buffer = 512; s.repeats = 3;
        s.host = "REAPER"; s.format = "VST3"; s.family = family;
        s.segments.push_back ({ Wave::sine, 1000., 0., -18., 48000, 1, "L/R" });
        return s;
    }
    explicit AutoListKeptRig (hypha::measure_face::SessionStage stage, const char* status)
    {
        using namespace hypha::measure_face;
        AutoSnapshot list;
        list.run = list.autoObservedRun = run; list.stage = stage; list.status = status;
        list.measured = 2; list.decided = 34; list.fileToken = 9; list.lastOrdinal = 2;
        SignalSnapshot signal;
        for (std::uint64_t n : { 1, 2 })
        {
            ObservedPoint point;
            point.selection = plan (400 + n, "LEVEL x FREQ");
            point.selection.origin = { run, n };
            point.selection.recipeCode = 11; point.trial = n;
            point.measured = point.coherent = true; point.delta = -3. * double (n);
            list.points.push_back (point);
            signal.plans.push_back (plan (500 + n, n == 1 ? "LEVEL x FREQ" : "LEVEL"));
            signal.plans.back().locked = false;
        }
        signal.selection = signal.plans.front();
        hypha::tests::prepareFixtureProcessor (*post, 48000, 512);
        post->setMeasureModePreference (0);
        LiveTimingFixtureAccess::showAutoList (*post, list, signal);
        view->setBounds (0, 0, 900, 600);
        view->setDomain (hypha::observatory::Domain::measure);
        view->restoreMeasureMode (0);
        view->readProductSnapshots = [this] (auto& a, auto& s) { return post->readProductSnapshots (a, s); };
        view->onPlanChange = [this] (const auto& chosen) { post->prepareProductPlan (chosen); };
        view->onMeasureModeChanged = [this] (auto mode) { post->setMeasureModePreference (mode); };
        poll();
    }
    void poll() { view->syncProductPanel (true); }
    void press (const char* id)
    {
        auto* button = dynamic_cast<juce::Button*> (view->findChildWithID (id));
        require (button != nullptr && button->onClick, id);
        button->onClick();
        poll();
    }
    int familiesOffered() const
    {
        int enabled = 0;
        for (int i = 0; i < 8; ++i)
            if (auto* family = view->findChildWithID ("measure-family-" + juce::String (i))) enabled += family->isEnabled() ? 1 : 0;
        return enabled;
    }
    hypha::measure_face::AutoSnapshot list()
    {
        hypha::measure_face::AutoSnapshot a; hypha::measure_face::SignalSnapshot s;
        require (post->readProductSnapshots (a, s), "read the list a newly opened editor would see");
        return a;
    }
};

// The one view copy: what another face's measurement left is not shown as this face's own.
void verifyResultViewScope()
{
    using namespace hypha::measure_face;
    using hypha::signal_product::scopeResultView;
    const auto done = [] (bool signalOwned)
    {
        AutoSnapshot a; a.run = 7; a.stage = SessionStage::complete; a.status = "PARTIAL 3"; a.measured = 3;
        a.signalOwnedStage = signalOwned;
        return a;
    };
    SignalSnapshot s;
    auto a = done (true);
    scopeResultView (0u, false, a, s);
    require (a.stage == SessionStage::idle && a.status.isEmpty() && a.measured == 0, "AUTO does not show a SIGNAL run as finished");
    a = done (false);
    scopeResultView (2u, true, a, s);
    require (a.stage == SessionStage::idle && a.status.isEmpty(), "SIGNAL does not show a finished AUTO as its own");
    a = done (false);
    s.selection.origin = { 7, 2 };
    scopeResultView (2u, true, a, s);
    require (a.stage == SessionStage::complete && a.measured == 3, "a plan opened from the list keeps the list as it was");
}

void verifyAutoListKept()
{
    using namespace hypha::measure_face;
    verifyResultViewScope();
    using hypha::signal_product::AutoListHold;
    AutoListKeptRig rig (SessionStage::complete, "PARTIAL 3");
    require (rig.view->selectResult ({ AutoListKeptRig::run, 2 }), "open a measured point as a SIGNAL plan");
    rig.poll();
    require (rig.view->selectedSignal().locked && rig.view->selectedSignal().origin.ordinal == 2, "plan taken from the result");
    require (rig.list().stage == SessionStage::complete, "a plan of the list leaves the list as it was");
    rig.press ("measure-lock");
    require (rig.view->hasSelectedPlan() && ! rig.view->selectedSignal().locked, "releasing the lock keeps the plan");
    require (rig.familiesOffered() > 0, "releasing the lock keeps the other plans selectable");
    auto kept = rig.list();
    require (kept.run == AutoListKeptRig::run && kept.points.size() == 2 && kept.fileToken == 9, "releasing the lock keeps the list");
    require (kept.stage == SessionStage::idle && kept.status.isEmpty(), "the new plan starts without the list's status");
    rig.press ("measure-lock");
    require (rig.view->selectedSignal().locked && rig.list().stage == SessionStage::complete, "locking again returns to the result");

    // A plan of the user's own, never part of the list.
    rig.post->prepareProductPlan (AutoListKeptRig::plan (777, "LEVEL"));
    rig.poll();
    require (rig.view->selectedSignal().plan == 777 && rig.list().points.size() == 2, "another plan keeps the list");
    rig.view->restoreMeasureMode (0);
    rig.post->setMeasureModePreference (0);
    kept = rig.list();
    require (kept.stage == SessionStage::complete && kept.status == "PARTIAL 3" && kept.fileToken == 9,
             "the AUTO page shows the finished list again");

    // A plan naming a list that is gone becomes the user's own, or the view would refuse it.
    LiveTimingFixtureAccess::endAutoList (*rig.post);
    auto orphan = AutoListKeptRig::plan (778, "LEVEL");
    orphan.origin = { AutoListKeptRig::run, 2 };
    rig.post->setMeasureModePreference (2);
    rig.view->restoreMeasureMode (2);
    rig.post->prepareProductPlan (orphan);
    rig.poll();
    require (rig.view->hasSelectedPlan() && rig.view->selectedSignal().plan == 778
        && ! rig.view->selectedSignal().origin.valid() && ! rig.view->selectedSignal().locked,
        "a plan without its list is still selected");

    // Stopped part-way: the same, and it never turns into a finished one.
    AutoListKeptRig partial (SessionStage::stopped, "STOP");
    require (partial.view->selectResult ({ AutoListKeptRig::run, 1 }), "open a point of a stopped list");
    partial.poll();
    partial.press ("measure-lock");
    require (partial.view->hasSelectedPlan() && partial.list().points.size() == 2, "a stopped list is kept");
    partial.post->setMeasureModePreference (0);
    require (partial.list().stage == SessionStage::stopped, "a stopped list stays stopped");

    // The hold belongs to one run. Another list never receives its stage.
    AutoListHold hold;
    AutoSnapshot first, second;
    first.run = 1; first.stage = SessionStage::complete; first.status = "COMPLETE";
    hold.lend (first);
    first.stage = SessionStage::complete; first.status = "-3.20 dB"; // a SIGNAL result on the same snapshot
    hold.lend (first);
    require (first.stage == SessionStage::idle && hold.stageOf (first) == SessionStage::complete, "lent twice, recorded once");
    second.run = 2; second.stage = SessionStage::measuring;
    auto other = hold;
    require (! other.giveBack (second) && second.stage == SessionStage::measuring, "another run is not touched");
    require (hold.giveBack (first) && first.stage == SessionStage::complete && first.status == "COMPLETE", "the list gets its own words back");
    std::cout << "AUTO list kept across SIGNAL plans PASS\n";
}
