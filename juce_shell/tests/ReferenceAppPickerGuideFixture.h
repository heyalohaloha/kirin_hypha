#pragma once
#include "../src/HyphaReferenceAppPickerGuide.h"

namespace hypha::tests::app_picker_guide_contract
{
using Snapshot = app_compare::PostAppSnapshot;
using Action = app_compare::PostAppAction;
using Phase = Snapshot::Phase;
using Reason = app_compare::PostHelperLifecycle::Reason;
using Line = reference_ui::AppPickerGuideLine;
using Model = reference_ui::AppPickerAfterEndGuide;

inline Snapshot app (Phase phase, std::uint64_t generation, Reason reason = Reason::none)
{
    Snapshot view;
    view.phase = phase;
    view.generation = generation;
    view.reason = reason;
    view.hostLive = true;
    if (phase == Phase::matching || phase == Phase::ready || phase == Phase::listening)
        view.selectedPid = 99;
    return view;
}

inline void confirmedEnd (Model& model)
{
    model.observe (app (Phase::listening, 11), true);
    model.accepted (Action::stop);
    auto ended = app (Phase::idle, 11, Reason::stopped);
    ended.aOutputConfirmed = true;
    model.observe (ended, true);
}

template<class Require>
void snapshots (Require require)
{
    for (const auto phase : { Phase::idle, Phase::listening, Phase::recovering })
    {
        // Before comparison and while replacing an active choice never inherit
        // an old explicit END. The recovering case models END not yet confirmed.
        for (const auto reason : { Reason::stopped, Reason::deadline, Reason::closed })
        {
            Model model;
            model.observe (app (phase, 11), true);
            if (phase == Phase::recovering) model.accepted (Action::stop);
            model.accepted (phase == Phase::listening ? Action::change : Action::choose);
            model.observe (app (Phase::choosing, 12), true);
            require (model.observe (app (Phase::idle, 12, reason), true) == Line::ordinary,
                     "first choice, retained comparison and unconfirmed END do not inherit a return");
        }
    }
    for (const auto reason : { Reason::stopped, Reason::deadline, Reason::closed })
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        require (model.observe (app (Phase::opening, 12), true) == Line::ordinary, "opening unmodified");
        require (model.observe (app (Phase::choosing, 12), true) == Line::ordinary, "choosing unmodified");
        auto done = app (reason == Reason::stopped ? Phase::idle : Phase::unavailable, 12, reason);
        require (model.observe (done, true) == (reason == Reason::stopped ? Line::chooseApp : Line::ordinary),
                 "after END: only no-choice stopped restores a neutral prompt; timeout or app close retains its reason");
    }
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        require (model.observe (app (Phase::idle, 11, Reason::stopped), true) == Line::ordinary, "older frame after request ignored");
        auto retiring = app (Phase::recovering, 12, Reason::stopped);
        retiring.pendingReturnEpoch = 12;
        require (model.observe (retiring, true) == Line::waitForDaw, "pending independent ordinary return");
        auto ended = app (Phase::idle, 12, Reason::stopped);
        require (model.observe (ended, true) == Line::chooseApp, "no pending or confirmed output; no Playing claim");
        ended.aOutputConfirmed = true;
        require (model.observe (ended, true) == Line::ordinary, "current independent output uses existing live heading");
        model.accepted (Action::choose);
        require (model.observe (app (Phase::idle, 13, Reason::stopped), true) == Line::chooseApp,
                 "repeat cancellation without depending on seeing the opening redraw");
        require (model.observe (app (Phase::idle, 14, Reason::stopped), true) == Line::ordinary,
                 "another generation without an accepted choose cannot inherit");
    }
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        model.observe (app (Phase::ready, 12), true);
        require (model.observe (app (Phase::idle, 12, Reason::stopped), true) == Line::ordinary,
                 "real selection cannot be reinterpreted as a no-choice dismissal");
    }
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        auto failed = app (Phase::idle, 12, Reason::stopped);
        failed.replacementFailure = Reason::appListFailed;
        require (model.observe (failed, true) == Line::ordinary, "existing list error survives");
    }
    for (const auto phase : { Phase::hidden, Phase::idle })
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        model.observe (app (phase, 12, Reason::stopped), phase != Phase::idle);
        require (model.observe (app (Phase::idle, 12, Reason::stopped), true) == Line::ordinary,
                 "leaving this surface or hiding its APP presentation does not keep the cue");
    }
    {
        Model model;
        confirmedEnd (model);
        model.accepted (Action::choose);
        auto lost = app (Phase::idle, 12, Reason::stopped);
        lost.hostLive = false;
        require (model.observe (lost, true) == Line::ordinary, "loss of current host does not produce a return claim");
        require (model.observe (app (Phase::idle, 12, Reason::stopped), true) == Line::ordinary,
                 "regaining host observation does not bring the dismissed context back");
    }
}
}
