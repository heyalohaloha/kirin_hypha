#pragma once

#include "PostHelperProductBundle.h"
#include "PostHelperRefCommands.h"
#include "PostHelperWorkerDispatch.h"
#include "AppCompareRefOutput.h"
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <utility>

namespace hypha::app_compare
{
// "Choose another app" while a comparison is armed or listening: a second chooser runs
// beside it, and nothing of the running comparison moves until an app is picked there.
// Product worker only. Session is one private child (the Mac worker session); the same
// decisions run in tests with a fake child. At most one extra child exists at a time.
template<class Session>
class PostHelperSourceReplacement final
{
public:
    using Clock = std::chrono::steady_clock;
    using Reason = PostHelperLifecycle::Reason;
    using Choice = decltype(std::declval<Session&>().pollAlongsideChoice());
    // Runs on its own thread: a launch and its hello can take over a second, and
    // the running comparison's audio must keep being read meanwhile.
    using Launch = std::function<std::unique_ptr<Session>(std::uint64_t)>;
    static constexpr auto chooserLimit = std::chrono::minutes(5); // two children never stay longer
    static constexpr auto showLimit = std::chrono::seconds(3);
    static constexpr auto noticeTime = std::chrono::seconds(5);

    PostHelperSourceReplacement(RefOutput& output, Launch opener)
        : route(output), launch(std::move(opener)) {}
    PostHelperSourceReplacement(const PostHelperSourceReplacement&) = delete;
    PostHelperSourceReplacement& operator=(const PostHelperSourceReplacement&) = delete;
    ~PostHelperSourceReplacement()
    {
        cancel();
        if (launching.valid()) launching.wait();
        for (int turn = 0; occupied() && turn < 200; ++turn)
        {
            service(Clock::now());
            if (occupied()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void waitForLaunch() const { if (launching.valid()) launching.wait(); }
    bool occupied() const noexcept { return launching.valid() || session != nullptr; }
    bool retrying() const noexcept { return retryPending; } // between the two attempts
    bool offering() const noexcept { return occupied() && ! closing; }
    bool chosen() const noexcept { return offering() && picked; }
    std::uint64_t epoch() const noexcept { return deferred ? deferred : generation; }
    Reason notice(Clock::time_point now) const noexcept { return now < noticeUntil ? reason : Reason::none; }
    bool busy(Clock::time_point now) const noexcept { return occupied() || retryPending || deferred || notice(now) != Reason::none; }

    // True when the request is consumed here and must not reach the comparison.
    bool intercept(PostAppAction action, const PostHelperRefCommands& commands,
                   bool comparisonAuthenticated, std::uint64_t nextEpoch, Clock::time_point now) noexcept
    {
        switch (action)
        {
            case PostAppAction::change:
                if (occupied())
                {
                    if (session && ! closing && ! picked && session->controlSessionAuthenticated(generation))
                        session->requestPickerForeground(); // explicit repeat; retain current route
                    return true;
                }
                if (commands.keepsComparisonDuringChoice())
                {
                    if (comparisonAuthenticated && nextEpoch) start(nextEpoch, now);
                    else fail(Reason::appListFailed, now); // do not downgrade an unconfirmed keeper to destructive change
                    return true;
                }
                route.chooseDifferentApp(); // nothing audible to keep: the ordinary change
                return false;
            case PostAppAction::stop:
            case PostAppAction::returnToA:
                cancel(); // ending the comparison closes its second chooser too
                return false;
            case PostAppAction::choose:
                if (closing && occupied() && commands.idle() && nextEpoch)
                {
                    if (!deferred) deferred = nextEpoch;
                    return true;
                }
                return offering() || deferred;
            case PostAppAction::start:
            case PostAppAction::listenA:
            case PostAppAction::listenApp: break;
        }
        return false;
    }

    // One nonblocking turn. A cancel, the limit, a lost child or a vanished app end
    // only the second child; the running comparison is never touched from here.
    // spareEpoch is an unused epoch for the one quiet retry of a chooser that did not show.
    void service(Clock::time_point now, std::uint64_t spareEpoch = 0) noexcept
    {
        if (deferred && !occupied()) start(std::exchange(deferred, 0), now);
        if (retryPending && !occupied() && spareEpoch)
        {
            retryPending = false;
            open(spareEpoch, now);
        }
        if (launching.valid())
        {
            if (launching.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            {
                if (!closing && now >= showDeadline) notShown(now);
                return;
            }
            try { session = launching.get(); }
            catch (...) { session.reset(); }
            if (! session)
            {
                if (! closing) fail(Reason::startFailure, now);
                return;
            }
            if (closing) session->retire(route);
            else if (! session->controlSessionAuthenticated(generation)) fail(Reason::startFailure, now);
        }
        if (! session) return;
        if (! closing && ! picked)
        {
            const auto step = session->pollAlongsideChoice();
            if (step == Choice::confirmed) picked = true;
            else if (step == Choice::cancelled) cancel();
            else if (step == Choice::retired) fail(Reason::startFailure, now);
            else if (!session->pickerPresentationReported() && now >= showDeadline) notShown(now);
            else if (now >= deadline) cancel();
        }
        if (! closing && picked && ! session->chosenSourceCurrent()) fail(Reason::closed, now);
        if (closing && session->pollRetired()) session.reset();
    }

    void cancel() noexcept
    {
        deferred = 0;
        retryPending = false;
        end();
    }

    // A picked app ends the comparison being kept, by the ordinary return path.
    template<class Owner>
    void commit(PostHelperRefCommands& commands, Owner& owner, std::uint64_t current) noexcept
    {
        if (! chosen() || ! commands.keepsComparisonDuringChoice()) return;
        route.chooseDifferentApp();
        const auto step = commands.replaceSource();
        if (step.result == PostAppRequestResult::accepted)
            (void) dispatchPostHelperEffect(owner, current, step.effect);
    }

    // Once the previous child is gone (picked, or ended for its own reason while the
    // chooser stayed open), the second child becomes the only one: an ordinary choice.
    template<class Owner>
    void adopt(PostHelperRefCommands& commands, Owner& owner) noexcept
    {
        using Event = PostHelperLifecycle::Event;
        if (! session || closing || ! commands.idle()) return;
        if (commands.request(PostAppAction::choose, generation, PostHelperBundleAdmission::verified)
                .result != PostAppRequestResult::accepted)
        {
            cancel();
            return;
        }
        const bool hadChoice = picked;
        picked = false;
        Session& taken = owner.adoptSession(std::move(session), generation);
        const auto ready = taken.publishAuthenticatedChooser(commands);
        if (! ready || ! dispatchPostHelperEffect(owner, generation, ready->effect))
        {
            (void) commands.observe(generation, Event::launchFailed);
            taken.retire(route);
        }
        else if (hadChoice)
        {
            if (taken.adoptChoice(commands)) owner.startWhenReady();
            else
            {
                (void) commands.observe(generation, Event::sourceClosed);
                taken.retire(route);
            }
        }
    }

private:
    void end() noexcept
    {
        if (! occupied()) return;
        closing = true;
        picked = false;
        if (session) session->retire(route);
    }
    // The chooser did not show in time (a busy computer): once, quietly, start it again.
    void notShown(Clock::time_point now) noexcept
    {
        if (retried) { fail(Reason::appListFailed, now); return; }
        retried = retryPending = true;
        end();
    }
    void start(std::uint64_t next, Clock::time_point now) noexcept
    {
        retried = retryPending = false; // a new press has its own retry
        open(next, now);
    }
    void open(std::uint64_t next, Clock::time_point now) noexcept
    {
        generation = next;
        closing = picked = false;
        reason = Reason::none;
        noticeUntil = {};
        deadline = now + chooserLimit;
        showDeadline = now + showLimit;
        try { launching = std::async(std::launch::async, launch, next); }
        catch (...) { fail(Reason::startFailure, now); }
    }
    void fail(Reason why, Clock::time_point now) noexcept
    {
        reason = why;
        noticeUntil = now + noticeTime;
        cancel();
    }

    RefOutput& route;
    const Launch launch;
    std::unique_ptr<Session> session;
    std::future<std::unique_ptr<Session>> launching;
    std::uint64_t generation = 0, deferred = 0;
    bool closing = false, picked = false, retried = false, retryPending = false;
    Reason reason = Reason::none;
    Clock::time_point deadline {}, showDeadline {}, noticeUntil {};
};
}
