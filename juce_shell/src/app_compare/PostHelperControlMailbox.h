#pragma once

#include "PostHelperProcessorPort.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <string_view>

namespace hypha::app_compare
{
// REF owner <-> backend worker. Non-RT only, one queued action, no job
// creation or I/O under the lock. An accepted request means queue admission.
class PostHelperControlMailbox final : public PostHelperProcessorPort
{
public:
    struct Request { PostAppAction action; std::uint64_t owner; };

    bool authenticatedProduct() const noexcept override
    {
        return owner.load(std::memory_order_acquire) != 0;
    }

    bool ownsVerifiedGeneration(std::uint64_t expectedOwner) const noexcept
    {
        return expectedOwner != 0 && owner.load(std::memory_order_acquire) == expectedOwner;
    }

    PostAppRequestResult request(PostAppAction action) noexcept override
    {
        const auto current = owner.load(std::memory_order_acquire);
        if (! current)
            return PostAppRequestResult::unavailable;
        const bool stopping = action == PostAppAction::stop || action == PostAppAction::returnToA;
        // A stop is never lost to a moment of contention (Astra 12-13 A-2): the worker holds the
        // gate only for a few field copies with no I/O, so the message thread may wait for it.
        std::unique_lock<std::mutex> lock(gate, std::defer_lock);
        if (stopping)
            lock.lock();
        else if (! lock.try_lock())
            return PostAppRequestResult::busy;
        if (owner.load(std::memory_order_acquire) != current
            || presentation.reason == PostHelperLifecycle::Reason::helperOutdated) // shown, never run
            return PostAppRequestResult::unavailable;
        if (queued && ! stopping)
            return PostAppRequestResult::busy;
        queued = Request {action, current}; // a safety stop supersedes an unconsumed start
        return PostAppRequestResult::accepted;
    }

    PostAppSnapshot snapshot() const noexcept override
    {
        const auto current = owner.load(std::memory_order_acquire);
        if (! current)
            return {};
        const std::unique_lock<std::mutex> lock(gate, std::try_to_lock);
        if (! lock || owner.load(std::memory_order_acquire) != current)
            return {};
        return presentation;
    }

private:
#if defined(__APPLE__)
    friend bool verifyPostHelperLaunchAvailability(PostHelperControlMailbox&, std::uint64_t,
                                                    std::string_view) noexcept;
#endif
    // Worker-only: call only after verifying the signed deployed helper, and
    // explicit live peer proof where applicable. No hidden default activation.
    bool activateVerifiedOwner(std::uint64_t verifiedOwner) noexcept
    {
        const std::lock_guard<std::mutex> lock(gate);
        if (verifiedOwner <= lastOwner || owner.load(std::memory_order_acquire) != 0)
            return false;
        queued.reset();
        // Signed helper availability makes the chooser entry visible. It
        // carries no session, capture permission, or actual output evidence.
        presentation = {PostAppSnapshot::Phase::idle, PostHelperLifecycle::Reason::none, 0, false};
        lastOwner = verifiedOwner;
        owner.store(verifiedOwner, std::memory_order_release);
        return true;
    }

public:
    // Keeps the entry on screen to say why, instead of hiding it. No request is accepted.
    void presentOutdatedHelper(std::uint64_t verifiedOwner) noexcept
    {
        if (! activateVerifiedOwner(verifiedOwner)) return;
        const std::lock_guard<std::mutex> lock(gate);
        presentation = {PostAppSnapshot::Phase::unavailable, PostHelperLifecycle::Reason::helperOutdated, 0, false};
    }

public:
    void revoke(std::uint64_t expectedOwner) noexcept
    {
        const std::lock_guard<std::mutex> lock(gate);
        if (expectedOwner == 0 || owner.load(std::memory_order_acquire) != expectedOwner)
            return;
        owner.store(0, std::memory_order_release);
        queued.reset();
        presentation = {};
    }

    std::optional<Request> take(std::uint64_t expectedOwner) noexcept
    {
        const std::lock_guard<std::mutex> lock(gate);
        if (expectedOwner == 0 || owner.load(std::memory_order_acquire) != expectedOwner
            || ! queued || queued->owner != expectedOwner)
            return {};
        const auto request = queued;
        queued.reset();
        return request;
    }

    void publish(std::uint64_t expectedOwner, PostAppSnapshot facts) noexcept
    {
        const std::lock_guard<std::mutex> lock(gate);
        if (expectedOwner != 0 && owner.load(std::memory_order_acquire) == expectedOwner)
            presentation = facts;
    }

private:
    mutable std::mutex gate;
    std::atomic<std::uint64_t> owner {0};
    std::uint64_t lastOwner = 0;
    std::optional<Request> queued;
    PostAppSnapshot presentation;
};

#if defined(__APPLE__)
// Worker only. Signed installed identity for chooser availability, not a
// live peer, capture permission, or audio. Observe running child separately.
bool verifyPostHelperLaunchAvailability(PostHelperControlMailbox&, std::uint64_t,
                                        std::string_view) noexcept;
#endif
}
