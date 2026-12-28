#pragma once
#include "HyphaMeasureLocalFile.h"
#include "HyphaThreadName.h"
#include "MeasureBackupMarks.h"
#include <atomic>
#include <mutex>

namespace hypha::measure_file
{
// The Rust result owner still checks and consumes the normal one-shot intent
// on the message thread. These callbacks only copy its immutable bytes.
struct FrozenMeasureFile
{
    juce::MemoryBlock json, csv;

    static std::uint8_t captureResult (void* context, const std::uint8_t* data, std::size_t length) noexcept
    {
        if (! context || ! data || ! length || length > maximumResultBytes) return 0;
        try
        {
            static_cast<FrozenMeasureFile*> (context)->json = juce::MemoryBlock (data, length);
            return 1; // buffer accepted by this local sink, not a durable receipt
        }
        catch (...) { return 0; }
    }

    static std::uint8_t captureAuto (void* context, const std::uint8_t* json, std::size_t n,
                                    const std::uint8_t* csv, std::size_t m) noexcept
    {
        if (! csv || ! m || m > maximumResultBytes || ! captureResult (context, json, n)) return 0;
        try
        {
            static_cast<FrozenMeasureFile*> (context)->csv = juce::MemoryBlock (csv, m);
            return 1; // no filesystem call at the result-owner boundary
        }
        catch (...) { return 0; }
    }
};

class MeasureFileWorker final : private juce::Thread
{
public:
    struct Intent
    {
        juce::File destination;
        std::uint64_t modeGeneration {}, authority {};
        bool automatic {}, sound {};
        std::uint64_t presentation {};
    };

    struct Completion
    {
        Intent intent;
        WriteReceipt receipt;
        std::uint8_t code { KIRIN_MEASURE_FILE_IO_FAILED };
        bool occupied {};
        const char* destinationIssue {};
        std::uint64_t epoch {};
    };

    MeasureFileWorker() : juce::Thread ("Hypha measure local file") {}
    ~MeasureFileWorker() override
    {
        // No detached callback or DAW pointer can outlive the plug-in image.
        // Like CaptureWorkAttachment, final owner destruction joins only here.
        // A confirmed save that is still waiting is written before the join.
        signalThreadShouldExit();
        notify();
        stopThread (-1);
    }

    // Editor-only control. Completing/retiring a UI ticket never waits for disk.
    bool busy() const noexcept { return inFlight; }
    void retire() noexcept { epoch.fetch_add (1, std::memory_order_acq_rel); }

    bool submit (Intent intent, FrozenMeasureFile data)
    {
        if (inFlight || data.json.getSize() == 0 || (intent.automatic && data.csv.getSize() == 0)) return false;
        std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (! lock.owns_lock()) return false;
        if (! isThreadRunning() && ! startThread (juce::Thread::Priority::low)) return false;
        pending.emplace (Job { std::move (intent), std::move (data), epoch.load (std::memory_order_acquire) });
        inFlight = true;
        notify();
        return true;
    }

   #if defined (KIRIN_MEASURE_FILE_WORKER_TEST)
    bool waitForCompletionForTest() { return idleAfterJob.wait (5000); }
   #endif

    std::optional<Completion> take()
    {
        if (! inFlight) return {};
        std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (! lock.owns_lock() || ! terminal) return {};
        auto result = std::move (*terminal);
        terminal.reset();
        inFlight = false;
        if (result.epoch != epoch.load (std::memory_order_acquire)) return {};
        return result;
    }

private:
    struct Job { Intent intent; FrozenMeasureFile data; std::uint64_t epoch; };

    void run() override
    { ::hypha::nameThisThread ("hypha-meas-file");
        for (;;)
        {
            std::optional<Job> job;
            {
                const std::lock_guard<std::mutex> lock (mutex);
                job.swap (pending);
                // Decided with the look at `pending`: a save confirmed just before the window closes is
                // either taken here or still seen on the next round, never left behind.
                if (! job && threadShouldExit()) return;
            }
            if (! job)
            {
               #if defined (KIRIN_MEASURE_FILE_WORKER_TEST)
                // A submission can precede the first wait. Consume its wake before
                // signalling idle so the next take() can use the real try_lock.
                if (wait (0)) continue;
                idleAfterJob.signal();
               #endif
                wait (-1);
                continue;
            }
            Completion done;
            done.intent = std::move (job->intent);
            done.epoch = job->epoch;
            const auto current = [this, &done] {
                return done.epoch == epoch.load (std::memory_order_acquire);
            };
            const auto& path = done.intent.destination;
            try
            {
                if (current())
                    done.destinationIssue = done.intent.sound ? explicitSoundDestinationIssue (path)
                        : explicitResultDestinationIssue (path, done.intent.automatic);
                if (current() && ! done.destinationIssue)
                {
                    // The accepted snapshot is immutable and user-confirmed. The
                    // existing final-name writer still owns order and no-overwrite.
                    // After a write has begun, retirement suppresses the old
                    // UI receipt but does not undo its explicitly selected file.
                    WriteDestination output { path, &done.receipt };
                    const auto* json = static_cast<const std::uint8_t*> (job->data.json.getData());
                    const auto n = job->data.json.getSize();
                    const auto rc = done.intent.automatic
                        ? writeAutoAndReceipt (&output, json, n,
                            static_cast<const std::uint8_t*> (job->data.csv.getData()), job->data.csv.getSize())
                        : writeResultAndReceipt (&output, json, n);
                    done.code = rc != 0 ? rc : KIRIN_MEASURE_FILE_IO_FAILED;
                    if (done.intent.automatic && rc == KIRIN_MEASURE_FILE_WRITTEN)
                        measure_backup::markSaved (json, n, job->data.csv.getData(), job->data.csv.getSize());
                    if (! done.receipt.publicationUncertain)
                    if (done.code == KIRIN_MEASURE_FILE_IO_FAILED)
                    {
                        if (done.intent.sound)
                            done.occupied = path.exists() || path.isSymbolicLink();
                        else
                            // A folder or final name can change while the worker
                            // writes. Show only a definite destination observation;
                            // preserve generic I/O uncertainty and JSON-only results.
                            done.destinationIssue = explicitResultDestinationIssue (path, done.intent.automatic);
                    }
                }
            }
            catch (...)
            {
                // Publish one uncertain failure and make the next explicit save usable.
                // An interrupted write can have left a file; never retry or infer its contents.
                done.code = KIRIN_MEASURE_FILE_IO_FAILED;
                done.receipt.publicationUncertain = true;
                done.destinationIssue = nullptr;
                done.occupied = false;
            }
            const std::lock_guard<std::mutex> lock (mutex);
            terminal.emplace (std::move (done));
        }
    }

   #if defined (KIRIN_MEASURE_FILE_WORKER_TEST)
    juce::WaitableEvent idleAfterJob;
   #endif
    std::mutex mutex;
    std::optional<Job> pending;
    std::optional<Completion> terminal;
    std::atomic<std::uint64_t> epoch {1};
    bool inFlight {}; // message thread only
};
}
