#pragma once

#include "PostHelperControlMailbox.h"
#include "PostHelperEffectOrder.h"
#include "PostHelperRefCommands.h"

namespace hypha::app_compare
{
// One action per scheduler turn. No native I/O here. The worker verifies
// peer ownership on non-launch operations, and its sink owns actual effects.
struct PostHelperNoIntercept { bool operator()(PostAppAction) const noexcept { return false; } };

template<class Sink, class Intercept = PostHelperNoIntercept>
bool servicePostHelperControlRequest(PostHelperControlMailbox& mailbox,
                                     PostHelperRefCommands& commands, Sink& sink,
                                     std::uint64_t owner, std::uint64_t nextEpoch,
                                     PostHelperBundleAdmission availability,
                                     Intercept intercept = {}) noexcept
{
    const auto queued = mailbox.take(owner);
    if (! queued)
        return false;
    if (intercept(queued->action))
        return true;

    const auto prior = commands.snapshot(true, false, 0);
    const bool teardown = queued->action == PostAppAction::stop
        || queued->action == PostAppAction::returnToA;
    using Phase = PostAppSnapshot::Phase;
    const bool peerRequired = prior.phase == Phase::choosing || prior.phase == Phase::ready
        || prior.phase == Phase::matching || prior.phase == Phase::listening;
    const auto step = ! teardown && peerRequired && prior.generation != 0
        && ! sink.controlSessionAuthenticated(prior.generation)
        ? commands.observe(prior.generation, PostHelperLifecycle::Event::ownerLost)
        : commands.request(queued->action, nextEpoch, availability);

    const auto now = commands.snapshot(true, false, 0);
    if (step.result == PostAppRequestResult::accepted
        && ! dispatchPostHelperEffect(sink, now.generation, step.effect))
    {
        if (now.generation != 0)
            sink.disarmE(now.generation);
        mailbox.revoke(owner);
        return false;
    }
    // The editor cannot assume E is audible on a UI action; the processor
    // can publish an actual observation separately.
    if (step.result == PostAppRequestResult::accepted)
        mailbox.publish(owner, now);
    return true;
}
}
