#pragma once
#include <atomic>
#include "HyphaThreadName.h"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include "HyphaModuleOwned.h"

namespace hypha::ui_write
{
// Keeps this module mapped until the process ends. The platform call is in HyphaUiWriteQueue.cpp.
bool pinThisModule();

// Non-RT only. Operation bodies must own their inputs, never capture UI/processor pointers.
// Queue mutex covers metadata alone: no filesystem call occurs under this lock.
class Queue final
{
public:
    using Clock = std::chrono::steady_clock;
    enum class Result { pending, persisted, failed, superseded, expired, cancelled };
    using Receipt = std::shared_ptr<std::atomic<Result>>;
    using Lifetime = std::shared_ptr<std::atomic<bool>>;
    using Guard = std::function<bool()>;
    using Operation = std::function<bool(const Guard&)>;
    using Pin = std::function<bool()>;
    static Lifetime lifetime() { return std::make_shared<std::atomic<bool>>(true); }
    static void cancel(const Lifetime& owner) { if (owner) owner->store(false); }

    explicit Queue(Pin pin = pinThisModule)
        : state(std::make_shared<State>()), pinModule(std::move(pin)),
          worker([s=state]{ ::hypha::nameThisThread ("hypha-ui-write"); run(std::move(s));}) {}
    ~Queue() { (void) stopFor(std::chrono::seconds(2)); }
    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;

    // Logical key distinguishes independent fields of the same preference file. One worker
    // preserves actual file write order, and coalesces updates to the same field.
    Receipt submit(std::string file, std::string field, bool durable, Lifetime owner,
                   Operation operation, Clock::time_point offered = Clock::now())
    {
        auto receipt = std::make_shared<std::atomic<Result>>(Result::pending);
        std::list<Job> replaced; // destroyed after unlock: a job may hold a file lease
        {
            std::lock_guard<std::mutex> guard(state->mutex);
            if (state->stopping) { receipt->store(Result::cancelled); return receipt; }
            for (auto it = state->jobs.begin(); it != state->jobs.end();)
            {
                const auto current = it++;
                // A queued durable write (a clear) is never dropped for a short-lived one.
                if (current->file != file || current->field != field || (current->durable && ! durable)) continue;
                current->receipt->store(Result::superseded);
                replaced.splice(replaced.end(), state->jobs, current);
            }
            state->jobs.push_back({std::move(file), std::move(field), durable, std::move(owner),
                            std::move(operation), offered, receipt});
        }
        state->wake.notify_one();
        return receipt;
    }

    // Module/plugin teardown, not editor callback. Short-lived work is cancelled;
    // durable work gets two seconds to finish before the module pin fallback.
    // Returns true when joined; false means deadline exceeded and pin fallback used.
    bool stopFor(std::chrono::milliseconds timeout)
    {
        if (!worker.joinable()) return true;
        {
            std::lock_guard<std::mutex> guard(state->mutex);
            state->stopping=true;
            for (auto& job : state->jobs)
                if (!job.durable) job.receipt->store(Result::cancelled);
            state->jobs.remove_if([](const Job& j){return !j.durable;});
        }
        state->wake.notify_one();
        std::unique_lock<std::mutex> guard(state->mutex);
        const bool ended=state->done.wait_for(guard,timeout,[this]{return state->exited;});
        guard.unlock();
        if (ended) { worker.join(); return true; }
        // Only a successful self-module lifetime pin makes detach safe. If the platform
        // cannot pin, retain the existing safe join; do not execute unmapped code.
        if (pinModule && pinModule()) { state->timedOut.store(true); worker.detach(); return false; }
        worker.join(); return false;
    }
    bool exceededDeadline() const noexcept { return state->timedOut.load(); }
    static bool finished(const Receipt& receipt) noexcept
    {
        return receipt && receipt->load() != Result::pending;
    }
    static bool persisted(const Receipt& receipt) noexcept
    {
        return receipt && receipt->load() == Result::persisted;
    }
    static Queue& shared()
    {
        static ModuleOwned<Queue> instance;
        return *instance;
    }

private:
    struct Job
    {
        std::string file, field;
        bool durable;
        Lifetime owner;
        Operation operation;
        Clock::time_point offered;
        Receipt receipt;
    };
    struct State
    {
        std::mutex mutex;
        std::condition_variable wake, done;
        std::list<Job> jobs;
        std::atomic<bool> stopping{false}, timedOut{false};
        bool exited=false;
    };
    static Result eligibility(const Job& job,const State& state)
    {
        if (!job.durable)
        {
            if (state.stopping.load() || (job.owner && !job.owner->load())) return Result::cancelled;
            const auto now=Clock::now();
            if (now < job.offered || now-job.offered >= std::chrono::milliseconds(1500))
                return Result::expired;
        }
        return Result::pending;
    }
    static void run(std::shared_ptr<State> s)
    {
        for (;;)
        {
            std::unique_lock<std::mutex> guard(s->mutex);
            s->wake.wait(guard,[&]{return s->stopping || !s->jobs.empty();});
            if (s->jobs.empty() && s->stopping)
            {
                s->exited=true; guard.unlock(); s->done.notify_all(); return;
            }
            Job job=std::move(s->jobs.front()); s->jobs.pop_front();
            guard.unlock();
            auto status=eligibility(job,*s);
            if (status!=Result::pending) { job.receipt->store(status); continue; }
            bool ok=false;
            try { ok=job.operation([&]{return eligibility(job,*s)==Result::pending;}); }
            catch (...) {}
            status=eligibility(job,*s);
            job.receipt->store(ok ? Result::persisted :
                (status == Result::pending ? Result::failed : status));
        }
    }
    std::shared_ptr<State> state;
    Pin pinModule;
    std::thread worker;
};
using Receipt = Queue::Receipt;
using Lifetime = Queue::Lifetime;
}
