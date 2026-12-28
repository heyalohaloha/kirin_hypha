#pragma once

#include "../src/HyphaFaultNotice.h"
#include "../src/HyphaFaultSources.h"
#include <string_view>

namespace hypha::tests::fault_cases::checks
{
using fault::Id;
using fault::Notices;
using fault::Operation;

constexpr bool saveTiming()
{
    Notices notices;
    notices.report (Id::write, 1.);
    if (notices.current (40.) != Id::write) return false;
    if (notices.current (45., false) != Id::none) return false;
    if (notices.current (150.) != Id::write || notices.current (174.99) != Id::write) return false;
    if (notices.current (175.) != Id::none) return false;

    notices.report (Id::write, 200.);
    if (notices.current (200., false) != Id::none) return false;
    notices.report ({ Id::write, Operation::diagnostic }, 210.);
    notices.resolved ({ Id::write, Operation::diagnostic });
    if (notices.current (300.) != Id::write || notices.current (329.99) != Id::write) return false;
    notices.resolved (Id::write);
    if (notices.current (329.99) != Id::none) return false;
    notices.report (Id::write, 340.);
    notices.report ({ Id::write, Operation::image }, 341.);
    notices.dismiss (Id::write);
    return notices.current (342.) == Id::none;
}

constexpr bool appRecovery (app_compare::PostHelperLifecycle::Event failure, Id expected)
{
    using namespace app_compare;
    using Event = PostHelperLifecycle::Event;
    using Phase = PostHelperLifecycle::Phase;
    PostHelperLifecycle control;
    PostAppSnapshot view {};
    Notices notices;
    const auto send = [&] (unsigned epoch, Event event)
    {
        const auto result = control.apply (epoch, event);
        view.phase = presentPostAppPhase (result.phase, result.reason);
        view.reason = result.reason;
        notices.observe (Notices::Source::app, fault::appFailure (view, true));
        return result.phase;
    };
    if (send (1, Event::startVerified) != Phase::starting || notices.current (0.) != Id::none) return false;
    if (failure == Event::captureUnavailable && send (1, Event::helloVerified) != Phase::choosing) return false;
    if (send (1, failure) != Phase::retiring || notices.current (1.) != Id::none) return false;
    view.aOutputConfirmed = true;
    if (send (1, Event::quiescent) != Phase::idle || notices.current (2.) != expected) return false;
    const auto* entry = fault::find (expected);
    if (! entry || ! *entry->event || ! *entry->impact || ! *entry->action || ! *entry->code) return false;
    if (send (1, Event::startVerified) != Phase::idle || notices.current (33.) != expected) return false;
    if (send (2, Event::startVerified) != Phase::starting || send (2, Event::helloVerified) != Phase::choosing)
        return false;
    if (send (1, failure) != Phase::choosing || notices.current (34.) != Id::none) return false;
    return send (2, Event::sourceChosen) == Phase::ready && send (2, Event::startChosen) == Phase::preparing
        && send (2, Event::audioReady) == Phase::armed && send (2, Event::outputObserved) == Phase::listening
        && notices.current (35.) == Id::none;
}

constexpr bool helperTimeout()
{
    return appRecovery (app_compare::PostHelperLifecycle::Event::timedOut, Id::appTimeout);
}

constexpr bool captureFailure()
{
    return appRecovery (app_compare::PostHelperLifecycle::Event::captureUnavailable, Id::appAudio);
}

constexpr bool versionRecovery()
{
    using namespace signal_product;
    if (std::string_view (fault::buildBlock) != "BLOCKED PRE POST BUILD MISMATCH"
        || std::string_view (stoppedRegistryFeedback ("ABI")) == fault::buildBlock
        || std::string_view (stoppedRegistryFeedback ("PAIR_PRE_ABSENT")) == fault::buildBlock) return false;

    Notices notices;
    notices.observeMeasurement (Id::build, 0., false);
    if (notices.current (0.) != Id::build) return false;
    notices.observeMeasurement (Id::build, 19., false);
    notices.observeMeasurement (Id::none, 20., false);
    if (notices.current (29.99) != Id::build || notices.current (30.) != Id::none) return false;
    notices.observeMeasurement (Id::build, 31., false);
    if (notices.current (31.) != Id::build) return false;
    notices.dismiss (Id::build);
    notices.observeMeasurement (Id::build, 32., false);
    if (notices.current (32.) != Id::none) return false;
    notices.observeMeasurement (Id::none, 33., true);
    notices.observeMeasurement (Id::build, 34., false);
    if (notices.current (34.) != Id::build) return false;
    notices.observeMeasurement (Id::none, 35., true);
    return notices.current (35.) == Id::none;
}

constexpr bool catalogTiming()
{
    for (const auto& entry : fault::table)
    {
        Notices n;
        if (fault::find (entry.id) != &entry) return false;
        n.report (entry.id, 0.);
        if (n.current (0.) != entry.id || n.current (29.99) != entry.id || n.current (30.) != Id::none)
            return false;
        n.report (entry.id, 31.);
        n.report (entry.id, 32.);
        if (n.current (32.) != entry.id) return false;
        n.dismiss (entry.id);
        if (n.current (33.) != Id::none) return false;
        n.report (entry.id, 34.);
        n.resolved (entry.id);
        if (n.current (35.) != Id::none) return false;
    }
    return true;
}
}
