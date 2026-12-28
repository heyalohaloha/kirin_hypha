#pragma once
#include "PostHelperProcessorPort.h"
#include "../live_compare/CallbackWallClock.h"
#include <algorithm>
#include <atomic>
#include <chrono>

namespace hypha::app_compare
{
constexpr bool shouldBindAppReturnRequest(std::uint64_t pending, std::uint64_t alreadyRequested) noexcept
{
    return pending != 0 && pending > alreadyRequested;
}

// One writer, the POST processing path. Only an exact completed callback may
// publish an affirmative pair. Retiring an action on the message thread
// changes the expected epoch/after boundary, never this callback-owned stamp.
class PostAppOutputWitness final
{
public:
    void publish(std::uint64_t epoch, std::uint64_t callback) noexcept
    {
        revision.fetch_add(1);
        observedEpoch.store(epoch);
        observedCallback.store(epoch != 0 ? callback : 0);
        revision.fetch_add(1);
    }

    PostAppHostFacts read(std::uint64_t host, bool live, std::uint64_t requested,
                          std::uint64_t requestedAfter) const noexcept
    {
        PostAppHostFacts result {host, 0, 0, live};
        const auto before = revision.load();
        if (before % 2 != 0 || ! live || requested == 0 || host <= requestedAfter)
            return result;
        const auto epoch = observedEpoch.load();
        const auto callback = observedCallback.load();
        if (before == revision.load() && epoch == requested && callback == host)
        {
            result.aEpoch = epoch;
            result.aCallback = callback;
        }
        return result;
    }

private:
    std::atomic<std::uint64_t> revision {0}, observedEpoch {0}, observedCallback {0};
};

// Return completion is an event. Keep its actual callback, never relabel
// it with the latest heartbeat or use it as evidence of current APP audio.
class PostAppReturnReceipt final
{
public:
    void confirm(std::uint64_t epoch, std::uint64_t callback, std::uint64_t after,
                 std::uint64_t format = 0) noexcept
    {
        if (!epoch || callback <= after) return;
        const auto sameEpoch = observedEpoch.load() == epoch;
        const auto previous = observedCallback.load();
        if (sameEpoch && (callback <= previous
            || (observedFormat.load() == format && previous > after))) return;
        revision.fetch_add(1);
        observedEpoch.store(epoch);
        observedCallback.store(callback);
        observedFormat.store(format);
        revision.fetch_add(1);
    }

    PostAppHostFacts read(std::uint64_t host, bool live, std::uint64_t requested,
                          std::uint64_t after, std::uint64_t format = 0) const noexcept
    {
        PostAppHostFacts result {host, 0, 0, live};
        const auto before = revision.load();
        if ((before & 1u) || !requested) return result;
        const auto epoch = observedEpoch.load();
        const auto callback = observedCallback.load();
        const auto confirmedFormat = observedFormat.load();
        if (epoch == requested && confirmedFormat == format && callback > after && callback <= host
            && before == revision.load())
        {
            result.aEpoch = requested;
            result.aCallback = callback;
        }
        return result;
    }
private:
    std::atomic<std::uint64_t> revision {}, observedEpoch {}, observedCallback {}, observedFormat {};
};

// Message thread only. An inactive host may stop calling POST altogether.
// Expiry dismisses the control wait only. It cannot generate a receipt.
class PostAppIdleWait final
{
public:
    using Clock = std::chrono::steady_clock;
    // The first UI poll may be delayed by closing the editor immediately
    // after the press. Count the quiet interval from the request itself.
    void begin(std::uint64_t request, std::uint64_t host, Clock::time_point now = currentTime()) noexcept
    {
        expected = request;
        callback = host;
        since = now;
    }
    bool expired(std::uint64_t request, std::uint64_t host, bool live,
                 Clock::time_point now = currentTime()) noexcept
    {
        if (request != expected || host != callback || live)
            begin(request, host, now);
        return request && !live && now - since >= std::chrono::seconds(2);
    }
private:
    static Clock::time_point currentTime() noexcept
    {
        const auto elapsed = std::chrono::nanoseconds(live_compare::callbackWallNanos());
        return Clock::time_point(std::chrono::duration_cast<Clock::duration>(elapsed));
    }
    Clock::time_point since {};
    std::uint64_t expected {}, callback {};
};

// UI-only evidence. The float path stages the result; only the outer
// native callback commits, including after copying the double scratch.
class PostAppNativeAuditionWitness final
{
public:
    class Block
    {
    public:
        Block(PostAppNativeAuditionWitness* target, const std::atomic<std::uint64_t>& callback) noexcept
            : owner(target), host(callback) { if (owner) owner->staged = 0; }
        ~Block() { if (owner) owner->finish(host.load(std::memory_order_acquire)); }
        Block(const Block&) = delete;
        Block& operator=(const Block&) = delete;
    private:
        PostAppNativeAuditionWitness* const owner;
        const std::atomic<std::uint64_t>& host;
    };

    void stage(std::uint64_t epoch, std::uint64_t format = 0) noexcept
    { staged = epoch; stagedFormat = format; }
    bool hasStaged() const noexcept { return staged != 0; } // outer audio callback only
    void clear() noexcept { staged = 0; finish(0); }
    bool current(std::uint64_t host, bool live, std::uint64_t epoch, std::uint64_t format = 0, std::uint64_t boundary = 0) const noexcept
    {
        return publishedFormat.load() == format && witness.read(host, live, epoch, boundary).aCallback != 0
            && publishedFormat.load() == format;
    }

private:
    void finish(std::uint64_t host) noexcept
    {
        if (staged || published)
        {
            witness.publish(host ? staged : 0, host);
            publishedFormat.store(staged ? stagedFormat : 0);
        }
        published = host != 0 && staged != 0;
    }
    PostAppOutputWitness witness;
    std::atomic<std::uint64_t> publishedFormat {};
    std::uint64_t staged = 0, stagedFormat = 0;
    bool published = false; // single audio callback writer
};

// Separate from the helper owner's END/retirement witness. A local DAW
// selection can be verified while an authenticated APP session remains armed.
class PostAppLocalDawWitness final
{
public:
    std::uint64_t request() const noexcept { return expected.load(std::memory_order_acquire); }
    void begin(std::uint64_t afterCallback) noexcept
    {
        if (serial == UINT64_MAX) return;
        expected.store(0, std::memory_order_release);
        after.store(afterCallback, std::memory_order_relaxed);
        idle.begin(serial + 1, afterCallback);
        expected.store(++serial, std::memory_order_release);
    }
    void cancel() noexcept { expected.store(0, std::memory_order_release); }
    void publish(std::uint64_t begun, std::uint64_t callback, bool ordinaryA,
                 std::uint64_t format = 0, std::uint64_t preparedAfter = 0) noexcept
    {
        if (!begun || request() != begun) return;
        const auto boundary = std::max(after.load(std::memory_order_relaxed), preparedAfter);
        if (ordinaryA && callback > boundary)
        {
            witness.confirm(begun, callback, boundary, format);
        }
    }
    bool pending(std::uint64_t host, bool live, std::uint64_t format = 0, std::uint64_t boundary = 0) const noexcept
    {
        const auto current = request();
        if (!current) return false;
        const auto result = witness.read(host, live, current, std::max(after.load(std::memory_order_relaxed), boundary), format);
        if (result.aCallback) return false;
        if (dismissedFormat != format) { dismissed = 0; dismissedFormat = format; }
        if (idle.expired(current, host, live)) dismissed = current;
        return dismissed != current;
    }
private:
    PostAppReturnReceipt witness;
    mutable PostAppIdleWait idle;
    mutable std::uint64_t dismissed {}, dismissedFormat {}; // message thread only
    std::atomic<std::uint64_t> expected {}, after {};
    std::uint64_t serial {}; // sole control-thread writer
};
}
