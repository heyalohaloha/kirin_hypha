#pragma once
// Included by AppCompareRefOutputTest.cpp: what the panel may claim about POST's output.
using Snapshot = hypha::app_compare::PostAppSnapshot;
using hypha::app_compare::presentAuthenticatedPostAppSnapshot;
using hypha::app_compare::leavesAppImmediately;
using hypha::app_compare::showsCurrentAppOutput;
using Action = hypha::app_compare::PostAppAction;
static_assert(leavesAppImmediately(Action::listenA) && leavesAppImmediately(Action::returnToA)
              && leavesAppImmediately(Action::stop));
static_assert(!leavesAppImmediately(Action::choose) && !leavesAppImmediately(Action::start)
              && !leavesAppImmediately(Action::change) && !leavesAppImmediately(Action::listenApp));
static_assert(showsCurrentAppOutput(true, true, true, false, 7, 7));
static_assert(!showsCurrentAppOutput(true, true, false, false, 7, 7));
static_assert(!showsCurrentAppOutput(true, true, true, true, 7, 7));
static_assert(!showsCurrentAppOutput(true, false, true, false, 7, 7));
static_assert(!showsCurrentAppOutput(false, true, true, false, 7, 7));
static_assert(!showsCurrentAppOutput(true, true, true, false, 6, 7));
static_assert(!showsCurrentAppOutput(true, true, true, false, 0, 0));
constexpr Snapshot unwitnessed {Snapshot::Phase::listening, {}, 0, true};
constexpr Snapshot claimed {Snapshot::Phase::listening, {}, 7, true};
static_assert(presentAuthenticatedPostAppSnapshot(unwitnessed, true, 0).phase == Snapshot::Phase::hidden);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, false, 7).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 6).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 7).phase == Snapshot::Phase::listening);
static_assert(! presentAuthenticatedPostAppSnapshot(claimed, true, 7).aOutputConfirmed);
constexpr Snapshot returning{Snapshot::Phase::recovering, hypha::app_compare::PostHelperLifecycle::Reason::returned, 7, false};
static_assert(presentAuthenticatedPostAppSnapshot(returning, true, 0, 7).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(returning, false, 0, 7).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(returning, true, 0, 6).aOutputConfirmed);
static_assert(! presentAuthenticatedPostAppSnapshot(claimed, true, 7, 7).aOutputConfirmed);

constexpr auto rematchingSnapshot (bool silence)
{
    Snapshot view = claimed;
    view.hostLive = view.twoMix = view.appChosen = view.rematchMeasuring = true;
    view.matchPercent = 100;
    view.rematchPercent = 37;
    view.outputSilent = silence;
    view.hearingApp = view.appSignal = ! silence;
    return presentAuthenticatedPostAppSnapshot (view, true, silence ? 0 : 7);
}
static_assert (presentsAudibleApp (rematchingSnapshot (false)));
static_assert (! presentsAudibleApp (rematchingSnapshot (true)));
static_assert (! rematchingSnapshot (true).aOutputConfirmed && rematchingSnapshot (true).outputSilent);
