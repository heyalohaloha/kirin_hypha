#pragma once
#include "ReferenceAudioPages.h"
#include "../HyphaThreadName.h"
#include "ReferencePinnedSource.h"
#include "../HyphaModuleOwned.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>
namespace hypha::reference_audition
{
// Private, non-RT preparation. It never operates on a controller or either live
// page bank. Only the worker owns and eventually destroys its manual spare.
class DevicePagePreparation final
{
    using Clock = std::chrono::steady_clock;
public:
    struct Position
    {
        std::int64_t start;
        int frames;
        bool operator== (Position other) const noexcept { return start == other.start && frames == other.frames; }
    };
    enum class Use { normal, blind, press };
    struct Identity
    {
        std::uint64_t configuration, selection, audition, normalSelection, mapping, outputGate;
        juce::String playback;
        AudioPages::OpenedPinnedSource previous;
        revision_detail::VerifiedDevice next;
        Use use = Use::normal;
    };
    struct Plan
    {
        Identity identity;
        RuntimeV2SourceRepository repository;
        std::shared_ptr<const RuntimeSource> receipt;
        double sampleRate;
        int channels;
        bool conversionApproved;
        std::int64_t cueStart, cueEnd;
        bool usesCueRegion, cueLoops;
        Position position;
        std::shared_ptr<revision_detail::DeviceReadWindow> reads;
    };
    class Ticket
    {
        friend class DevicePagePreparation;
        std::uint64_t serial = 0;
    };
    enum class State { unknown, pending, prepared, staged, expired, cancelled, unavailable };

private:

    DevicePagePreparation()
    {
        try { worker = std::thread ([this] { run(); }); } catch (...) {}
    }

public:
    static std::shared_ptr<DevicePagePreparation> acquire()
    {
        // The pool owns workers through module shutdown. A cancelled read may
        // outlive its controller, but only holds its original reservation.
        (void) revision_detail::service();
        static std::mutex poolMutex;
        static ModuleOwned<std::vector<std::shared_ptr<DevicePagePreparation>>> owned; auto& pool = *owned;
        const std::lock_guard<std::mutex> guard (poolMutex);
        for (auto& candidate : pool)
            if (candidate.use_count() == 1)
            {
                const std::unique_lock<std::mutex> lock (candidate->mutex, std::try_to_lock);
                if (lock.owns_lock() && !candidate->slot && !candidate->reclaiming && candidate->worker.joinable()) return candidate;
            }
        auto candidate = std::shared_ptr<DevicePagePreparation> (new DevicePagePreparation);
        if (!candidate->worker.joinable()) return {};
        pool.push_back (candidate);
        return candidate;
    }

    ~DevicePagePreparation()
    {
        { const std::lock_guard<std::mutex> lock (mutex); stopping = true; }
        changed.notify_all();
        if (worker.joinable()) worker.join();
    }

public:
    std::optional<Ticket> tryAdmit (const Plan& plan, Clock::time_point deadline)
    {
        const auto budget = deadline - Clock::now();
        if (!valid (plan) || budget <= std::chrono::milliseconds::zero() || budget > maximumBudget)
            return {};
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || !worker.joinable() || stopping || slot
            || nextSerial == std::numeric_limits<std::uint64_t>::max())
            return {};
        std::unique_ptr<Reservation> reserved;
        try { reserved = std::make_unique<Reservation> (plan, deadline); }
        catch (...) { return {}; }
        reserved->ticket.serial = ++nextSerial;
        const auto result = reserved->ticket;
        slot = std::move (reserved);
        changed.notify_one();
        return result;
    }

    bool trySetPosition (Ticket ticket, const Identity& expected, Position position)
    {
        if (!validPosition (position)) return false;
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || !isOwned (ticket, expected) || stopped (*slot) != State::pending)
            return false;
        if (!(slot->position == position))
        {
            if (slot->state == State::prepared && readyFor (*slot->pages, slot->plan, position))
            {
                slot->position = position;
                return true;
            }
            if (slot->positionGeneration == std::numeric_limits<std::uint64_t>::max()) return false;
            slot->position = position;
            ++slot->positionGeneration;
            slot->state = State::pending;
            changed.notify_one();
        }
        return true;
    }

    // A prepared observation means only these private pages were ready for this exact
    // position. It is not a capability to swap playback, and does not return a bank.
    State tryObserve (Ticket ticket, const Identity& expected, Position position)
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || ticket.serial == 0) return State::unknown;
        // A retired ticket retains only its terminal status, never source/bank ownership.
        if (ticket.serial == terminal.serial) return terminalState;
        if (!isOwned (ticket, expected) || !(slot->position == position)) return State::unknown;
        const auto stoppedNow = stopped (*slot);
        return stoppedNow == State::pending ? slot->state : stoppedNow;
    }

    // Recheck the actual prepared bank for the caller's latest ordinary V block, which
    // may be inside already ready pages even after the transport advanced from the seek.
    // Observation only: no bank pointer, transfer or permission escapes this lock.
    bool tryProbePrepared (Ticket ticket, const Identity& expected, Position block,
                           std::int64_t cueStart, std::int64_t cueEnd, bool cueLoops)
    {
        if (!validPosition (block)) return false;
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || !isOwned (ticket, expected) || stopped (*slot) != State::pending
            || slot->state != State::prepared || !slot->pages)
            return false;
        return preparedMatches (*slot, block, cueStart, cueEnd, cueLoops);
    }

   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    inline static std::atomic<void (*)()> beforePathCheckForTest {nullptr};
    bool waitPreparedForTest (Ticket ticket)
    {
        std::unique_lock<std::mutex> lock (mutex);
        return changed.wait_for (lock, std::chrono::seconds (4), [&] {
            return !slot || slot->ticket.serial != ticket.serial || slot->state == State::prepared;
        }) && slot && slot->ticket.serial == ticket.serial;
    }
    bool waitIdleForTest()
    {
        std::unique_lock<std::mutex> lock (mutex);
        return changed.wait_for (lock, std::chrono::seconds (5), [&] { return !slot; });
    }
   #endif
    bool tryCancel (Ticket ticket, const Identity& expected)
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || !isOwned (ticket, expected) || slot->state == State::staged) return false;
        slot->state = State::cancelled;
        changed.notify_one();
        return true;
    }

private:
    friend class RuntimeV2Controller;
    friend struct VReaderSwapFixture;

    // The controller must still own and acknowledge the inactive closed slot.
    // Starting a cold refill is a separate non-audio step, never an adoption.
    static bool prepareStandbyRefill (AudioPages& standby, std::uint64_t standbyOpen) noexcept
    {
        return standby.prepareClosedVersionRefill (standbyOpen);
    }

    struct StagedReceipt
    {
        std::uint64_t openGeneration;
        Clock::time_point deadline;
    };

    std::optional<StagedReceipt> tryStagePrepared (Ticket ticket, const Identity& expected, Position block,
        std::int64_t cueStart, std::int64_t cueEnd, bool cueLoops, AudioPages& standby, std::uint64_t standbyOpen)
    {
        if (!validPosition (block)) return {};
        std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (!lock.owns_lock() || !isOwned (ticket, expected) || stopped (*slot) != State::pending
            || slot->state != State::prepared || !slot->pages || !preparedMatches (*slot, block, cueStart, cueEnd, cueLoops))
            return {};
        const auto generation = standby.tryStageVersionPages (*slot->pages, standbyOpen, slot->pages->openGeneration(), block.start);
        if (!generation) return {};
        const StagedReceipt staged {*generation, slot->deadline};
        slot->state = State::staged;
        changed.notify_one(); // Worker retires only its displaced, private resources.
        lock.unlock();
        standby.notify();
        return staged;
    }

    static bool probeStagedVersionPages (const AudioPages& standby, std::uint64_t generation,
        const RuntimeSource& receipt, const revision_detail::VerifiedDevice& expected, Position block,
        std::int64_t cueStart, std::int64_t cueEnd, bool cueLoops)
    {
        if (!validPosition (block) || generation == 0) return false;
        const juce::ScopedTryLock reader (standby.readerLock);
        if (!reader.isLocked() || standby.openGeneration() != generation
            || standby.decode->openedAtGeneration != generation || !standby.sourceOpen() || standby.sourceUnavailable())
            return false;
        const auto& owner = standby.decode->openedPinnedSource;
        if (!owner || &owner->receipt() != &receipt || !owner->openedDevice() || !sameDevice (*owner->openedDevice(), expected))
            return false;
        const juce::ScopedTryLock cue (standby.cueLock);
        if (!cue.isLocked() || standby.pinnedCueStart != cueStart || standby.pinnedCueEnd != cueEnd || standby.pinnedCueLoops != cueLoops)
            return false;
        // Observation only. A later commit must use the same destination,
        // transport/selection permission and device proof in its own fence.
        return readyFor (standby, block, true, cueStart, cueEnd, cueLoops)
            && revision_detail::service().tryMatchesVerifiedDevice (receipt, expected);
    }

    struct Reservation
    {
        Reservation (Plan p, Clock::time_point until)
            : plan (std::move (p)), deadline (until), position (plan.position) {}
        const Plan plan;
        const Clock::time_point deadline;
        Ticket ticket;
        Position position; // mutex
        std::uint64_t positionGeneration = 1; // mutex
        State state = State::pending; // mutex
        std::unique_ptr<AudioPages> pages; // worker only; observers may read while mutex and prepared
    };

    static constexpr auto maximumBudget = std::chrono::milliseconds (3000);
    static constexpr auto refillBackoff = std::chrono::milliseconds (25);
    static constexpr int refillLimitPerPosition = 4;
    static bool sameDevice (const revision_detail::VerifiedDevice& a, const revision_detail::VerifiedDevice& b)
    {
        return a.authority == b.authority && a.generation == b.generation && a.invalidation == b.invalidation
            && revision_detail::equal (a.revision, b.revision);
    }

    static bool validPosition (Position p) noexcept
    {
        return p.start >= 0 && p.frames > 0 && p.frames <= 16384;
    }

    static bool valid (const Plan& p)
    {
        const auto& id = p.identity;
        if (!p.reads || !p.receipt || !id.previous.owner || id.previous.openGeneration == 0 || id.playback.isEmpty()
            || id.configuration == 0 || id.selection == 0 || id.audition == 0
            || id.normalSelection == 0 || (id.use != Use::press && id.outputGate == 0) || id.mapping % 2 != 0
            || &id.previous.owner->receipt() != p.receipt.get() || id.previous.owner->hasPrivateCopy()
            || !validPosition (p.position) || !std::isfinite (p.sampleRate) || p.sampleRate < 8000.0
            || p.sampleRate > 384000.0 || (p.channels != 1 && p.channels != 2)
            || (p.cueLoops && !p.usesCueRegion)
            || (p.usesCueRegion && (p.cueStart < 0 || p.cueEnd <= p.cueStart)))
            return false;
        const auto& opened = id.previous.owner->openedDevice();
        return opened && opened->authority && id.next.authority == opened->authority
            && (id.use != Use::normal || id.next.invalidation == opened->invalidation)
            && id.next.generation > opened->generation
            && (revision_detail::mayRevalidateDeviceChange (opened->revision, id.next.revision)
                || revision_detail::equal (opened->revision, id.next.revision))
            && revision_detail::equal (opened->revision, id.previous.owner->openedRevision());
    }

    bool isOwned (Ticket ticket, const Identity& expected) const
    {
        if (!slot || ticket.serial == 0 || ticket.serial != slot->ticket.serial) return false;
        const auto& id = slot->plan.identity;
        return id.configuration == expected.configuration && id.selection == expected.selection
            && id.use == expected.use && id.audition == expected.audition && id.normalSelection == expected.normalSelection
            && id.mapping == expected.mapping && id.outputGate == expected.outputGate && id.playback == expected.playback
            && id.previous.owner == expected.previous.owner && id.previous.openGeneration == expected.previous.openGeneration
            && sameDevice (id.next, expected.next);
    }

    State stopped (const Reservation& job) const
    {
        if (stopping || job.state == State::cancelled) return State::cancelled;
        if (Clock::now() >= job.deadline) return State::expired;
        if (job.state == State::unavailable || job.state == State::staged) return job.state;
        return State::pending;
    }

    void run()
    { ::hypha::nameThisThread ("hypha-ref-dev");
        for (;;)
        {
            Reservation* job = nullptr;
            std::unique_ptr<Reservation> retired;
            {
                std::unique_lock<std::mutex> lock (mutex);
                changed.wait (lock, [&] { return stopping || slot; });
                if (stopping) retired = std::move (slot);
                else job = slot.get(); // Only the worker removes a slot.
            }
            if (job == nullptr) return; // Even an unstarted reservation is reclaimed here.
            try
            {
               #if JUCE_MAC
                revision_detail::DeviceIO io (job->plan.receipt->absolutePath, job->deadline, stopping);
                revision_detail::DeviceIO::Binding binding (io);
               #endif
                prepare (*job);
            }
            catch (...) { markUnavailable (*job); }
            // Removing the slot takes it out of every observer, before destruction here off lock.
            {
                const std::lock_guard<std::mutex> lock (mutex);
                terminal = job->ticket;
                const auto finished = stopped (*job);
                terminalState = job->state == State::unavailable || finished == State::pending ? State::unavailable : finished;
                if (terminalState == State::unavailable) job->plan.reads->unavailable.store (true);
                reclaiming = true;
                retired = std::move (slot);
                changed.notify_all();
            }
            retired.reset();
            { const std::lock_guard<std::mutex> lock (mutex); reclaiming = false; }
        }
    }

    void prepare (Reservation& job)
    {
        const auto& plan = job.plan;
        const auto& expected = plan.identity.next;
        {
            const std::lock_guard<std::mutex> lock (mutex);
            if (stopped (job) != State::pending) return;
        }
        auto reader = plan.repository.prepareDetachedReader (plan.receipt, expected);
        if (!reader) { markUnavailable (job); return; }
        reader->limitStandbyReads (plan.reads);
        Position first {0, 0};
        {
            const std::lock_guard<std::mutex> lock (mutex);
            if (stopped (job) != State::pending) return;
            first = job.position; // Coalesce a seek while the independent hash was pending.
        }
        auto spare = std::make_unique<AudioPages> (AudioPages::ServiceMode::manual);
        if (spare->openPinned (std::move (reader), plan.repository, plan.sampleRate, plan.channels,
                               plan.conversionApproved, first.start).isNotEmpty())
        { markUnavailable (job); return; }
        spare->setPinnedCue (plan.cueStart, plan.cueEnd, plan.cueLoops);
        {
            const std::lock_guard<std::mutex> lock (mutex);
            if (stopped (job) != State::pending) return;
            job.pages = std::move (spare);
        }
        auto& pages = *job.pages;
        std::uint64_t lastPosition = 0;
        int attempts = 0;
        for (;;)
        {
            Position target {0, 0};
            std::uint64_t generation = 0;
            {
                const std::lock_guard<std::mutex> lock (mutex);
                if (stopped (job) != State::pending) return;
                target = job.position;
                generation = job.positionGeneration;
            }
            if (generation != lastPosition) { lastPosition = generation; attempts = 0; }
            pages.request (target.start);
            if (!readyFor (pages, plan, target)) pages.service();
            const auto isReady = readyFor (pages, plan, target)
                && !pages.sourceUnavailable() && !pages.sourceInvalidated()
                && exactProofAfterRead (plan);
            std::unique_lock<std::mutex> lock (mutex);
            if (stopped (job) != State::pending) return;
            if (job.positionGeneration != generation)
            {
                if (!isReady || !readyFor (pages, plan, job.position)
                    || !revision_detail::service().tryMatchesVerifiedDevice (*plan.receipt, expected)) continue;
                generation = job.positionGeneration;
            }
            if (isReady)
            {
                job.state = State::prepared;
                changed.notify_all();
            }
            if (isReady || ++attempts >= refillLimitPerPosition)
                changed.wait_until (lock, job.deadline, [&] {
                    return stopped (job) != State::pending || job.positionGeneration != generation;
                });
            else
                changed.wait_until (lock, std::min (job.deadline, Clock::now() + refillBackoff), [&] {
                    return stopped (job) != State::pending || job.positionGeneration != generation;
                });
        }
    }

    static bool readyRange (const AudioPages& pages, std::int64_t start, int frames)
    {
        const auto pageFrames = pages.cachedPageFrames();
        const auto length = pages.lengthInSamples();
        if (pageFrames <= 0 || start < 0 || start >= length || frames > length - start) return false;
        while (frames > 0)
        {
            const auto count = std::min (frames, pageFrames - static_cast<int> (start % pageFrames));
            if (!pages.readyAt (start, count)) return false;
            start += count;
            frames -= count;
        }
        return true;
    }

    static bool readyFor (const AudioPages& pages, Position target, bool usesCueRegion,
                          std::int64_t cueStart, std::int64_t cueEnd, bool cueLoops)
    {
        if (target.frames > pages.cachedPageFrames()) return false;
        if (!usesCueRegion) return readyRange (pages, target.start, target.frames);
        if (cueEnd > pages.lengthInSamples() || target.start < cueStart || target.start >= cueEnd)
            return false;
        const auto remainingAtHead = cueEnd - target.start;
        if (!cueLoops && target.frames > remainingAtHead) return false;
        const auto head = static_cast<int> (std::min<std::int64_t> (target.frames, remainingAtHead));
        if (!readyRange (pages, target.start, head)) return false;
        const auto wrapped = static_cast<int> (std::min<std::int64_t> (target.frames - head, cueEnd - cueStart));
        return wrapped == 0 || readyRange (pages, cueStart, wrapped);
    }

    static bool readyFor (const AudioPages& pages, const Plan& plan, Position target)
    {
        return readyFor (pages, target, plan.usesCueRegion, plan.cueStart, plan.cueEnd, plan.cueLoops);
    }

    static bool preparedMatches (const Reservation& prepared, Position block,
        std::int64_t cueStart, std::int64_t cueEnd, bool cueLoops)
    {
        const auto& plan = prepared.plan;
        const auto& pages = *prepared.pages;
        return plan.usesCueRegion && plan.cueStart == cueStart && plan.cueEnd == cueEnd && plan.cueLoops == cueLoops
            && readyFor (pages, plan, block) && !pages.sourceUnavailable() && !pages.sourceInvalidated()
            && revision_detail::service().tryMatchesVerifiedDevice (*plan.receipt, plan.identity.next);
    }

    static bool exactProofAfterRead (const Plan& plan)
    {
        const auto& expected = plan.identity.next;
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (auto hook = beforePathCheckForTest.load()) hook();
       #endif
        RuntimeFileRevision current;
        if (!plan.repository.readSourceRevision (*plan.receipt, current) || !revision_detail::equal (current, expected.revision))
            return false;
        const auto proof = revision_detail::service().readVerifiedDevice (*plan.receipt);
        return proof && sameDevice (*proof, expected);
    }

    void markUnavailable (Reservation& job)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        if (stopped (job) == State::pending)
        { job.state = State::unavailable; job.plan.reads->unavailable.store (true); }
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::unique_ptr<Reservation> slot;
    Ticket terminal;
    State terminalState = State::unknown;
    std::uint64_t nextSerial = 0;
    std::atomic<bool> stopping {false};
    bool reclaiming = false;
    std::thread worker;
};

struct RuntimeDevicePageProbe
{
    DevicePagePreparation::Ticket ticket;
    DevicePagePreparation::Identity identity;
    int nextBlockFrames; // exact ordinary callback size, never guessed from the ready span
};

}
