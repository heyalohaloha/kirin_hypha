#pragma once
#include "HyphaMeasureFileWorker.h"
#include "HyphaThreadName.h"
#include "MeasureBackupCatalogPolicy.h"
#include "MeasureBackupMarks.h"
#include "HyphaMetricChainOwner.h"
#include <condition_variable>
#include <map>
#include <memory>
#include <set>
#include <thread>

namespace hypha::measure_backup
{
// Worker owns bytes, never a pointer to the DAW, processor, editor, or journal.
// The processor's worker also holds "<tag>.owner" for each backup it wrote, until the plug-in
// instance ends or its process dies. A held backup belongs to a live measurement: another
// instance neither offers it, recovers it, discards it, nor lets retention remove it.
// The same instance's editor passes those tags (ownTags) and may offer its own earlier ones.
class Worker
{
public:
    using Frozen = measure_file::FrozenMeasureFile;
    enum class Action { backup, scan, recover, discard };
   #if defined (KIRIN_MEASURE_RECOVERY_NATIVE_FIXTURE)
    enum class FixtureStep { scanEntered, beforeReady, beforeRecoveryInstall };
    inline static void (*fixtureObserve) (FixtureStep, const juce::File&) = nullptr;
   #endif
    struct Completion
    {
        Action action {};
        std::uint64_t token {};
        Receipt files {};
        std::string tag;
        juce::File destination;
        measure_file::WriteReceipt check;
    };

    ~Worker()
    {
        {
            const std::lock_guard<std::mutex> lock (mutex);
            closing = true;
        }
        available.notify_one();
        if (thread.joinable()) thread.join();
    }

    bool readyForWrite()
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        return lock.owns_lock() && ! closing && ! occupied;
    }

    bool submit (std::uint64_t token, Frozen data)
    {
        if (! token || ! data.json.getSize() || ! data.csv.getSize()) return false;
        return enqueue ({ Action::backup, token, std::move (data), {}, {} });
    }

    // Tags this instance's writing worker holds. Never waits for a file operation.
    std::vector<std::string> ownTags() const
    {
        const std::lock_guard<std::mutex> lock (tagsMutex);
        return tags;
    }

    bool scan (std::vector<std::string> own = {}) { return enqueue ({ Action::scan, 0, {}, {}, {}, std::move (own) }); }

    bool recover (const std::string& tag, const juce::File& destination, std::vector<std::string> own = {})
    {
        return ownTag (tag) && destination != juce::File {}
            && enqueue ({ Action::recover, 0, {}, tag, destination, std::move (own) });
    }

    bool discard (const std::string& tag, std::vector<std::string> own = {})
    {
        return ownTag (tag) && enqueue ({ Action::discard, 0, {}, tag, {}, std::move (own) });
    }

    std::optional<Completion> take()
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (! lock.owns_lock() || ! result) return {};
        auto done = result;
        result.reset();
        occupied = false;
        return done;
    }

private:
    struct Job
    {
        Action action;
        std::uint64_t token;
        Frozen data;
        std::string tag;
        juce::File destination;
        std::vector<std::string> own; // this instance's tags: held by us, not by someone else
    };

    bool enqueue (Job job)
    {
        const std::unique_lock<std::mutex> lock (mutex, std::try_to_lock);
        if (! lock.owns_lock() || closing || occupied) return false;
        if (! thread.joinable())
        {
            try { thread = std::thread ([this] { run(); }); }
            catch (...) { return false; }
        }
        pending.emplace (std::move (job));
        occupied = true;
        available.notify_one();
        return true;
    }

    static std::string nextTag (const juce::File& root)
    {
        const auto time = nextTime (static_cast<std::uint64_t> (std::max<juce::int64> (0, juce::Time::currentTimeMillis())),
                                    plainEntries (root));
        const auto id = juce::Uuid().toString().removeCharacters ("-").toLowerCase().toStdString();
        return "auto-" + time + "-" + id;
    }

    static bool exactFile (const juce::File& file)
    {
        return file.existsAsFile() && ! file.isSymbolicLink() && file.getSize() > 0
            && static_cast<std::uint64_t> (file.getSize()) <= measure_file::maximumResultBytes;
    }

    static juce::File fileFor (const juce::File& root, const std::string& tag)
    {
        return root.getChildFile (juce::String::fromUTF8 (tag.c_str()) + measure_file::resultExtension);
    }

    static juce::String proof (const Frozen& data)
    {
        return proofText (data.json.getData(), data.json.getSize(), data.csv.getData(), data.csv.getSize());
    }

    using Held = std::map<std::string, std::unique_ptr<metric_needle::ChainOwner>>;

    static juce::File ownerFile (const juce::File& json) { return json.withFileExtension ("owner"); }

    static bool knownMarker (const juce::File& marker)
    {
        return marker.existsAsFile() && ! marker.isSymbolicLink() && marker.getSize() == 158
            && marker.loadFileAsString().startsWith ("Kirin Hypha AUTO recovery 1\n");
    }

    static std::optional<Frozen> read (const juce::File& json)
    {
        const auto csv = json.withFileExtension ("csv"), marker = json.withFileExtension ("ready");
        Frozen data;
        if (! exactFile (json) || ! exactFile (csv) || ! knownMarker (marker)
            || ! json.loadFileAsData (data.json) || ! csv.loadFileAsData (data.csv)
            || ! data.json.getSize() || ! data.csv.getSize()
            || data.json.getSize() > measure_file::maximumResultBytes || data.csv.getSize() > measure_file::maximumResultBytes
            || marker.loadFileAsString() != proof (data)) return {};
        return data;
    }

    static bool erase (const juce::File& json)
    {
        const auto csv = json.withFileExtension ("csv"), ready = json.withFileExtension ("ready");
        if (! exactFile (json) || ! exactFile (csv) || ! knownMarker (ready)
            || ! storage::write_guard::permitMutation (json) || ! storage::write_guard::permitMutation (csv)
            || ! storage::write_guard::permitMutation (ready) || ! ready.deleteFile()) return false;
        const auto jsonRemoved = json.deleteFile(), csvRemoved = csv.deleteFile();
        for (const auto& extra : { ownerFile (json), savedMark (json) })
            if (extra.existsAsFile() && ! extra.isSymbolicLink() && storage::write_guard::permitMutation (extra))
                extra.deleteFile();
        return jsonRemoved && csvRemoved;
    }

    static std::vector<Entry> plainEntries (const juce::File& root)
    {
        std::vector<Entry> out;
        for (const auto& json : root.findChildFiles (juce::File::findFiles, false, "auto-*.hyphameasure"))
        {
            const auto base = json.getFileNameWithoutExtension();
            const auto tag = base.toStdString();
            if (! ownTag (tag)) continue;
            const auto csv = json.withFileExtension ("csv");
            const auto complete = json.withFileExtension ("ready");
            out.push_back ({ tag, exactFile (json) && knownMarker (complete), exactFile (csv) });
        }
        return out;
    }

    // Held by another live instance. When the claim cannot be decided, it counts as held.
    static bool heldElsewhere (const juce::File& json, const std::string& tag, const Held& mine,
                               const std::vector<std::string>& own = {})
    {
        const auto owner = ownerFile (json);
        if (mine.count (tag) != 0 || std::find (own.begin(), own.end(), tag) != own.end()
            || ! owner.existsAsFile()) return false;
        return owner.isSymbolicLink() || ! metric_needle::ChainOwner (owner).acquired();
    }

    static std::vector<Entry> entries (const juce::File& root, const Held& mine,
                                       const std::vector<std::string>& own = {})
    {
        auto out = plainEntries (root);
        for (auto& entry : out)
        {
            const auto json = fileFor (root, entry.tag);
            entry.saved = savedMark (json).exists();
            entry.unowned = ! ownerFile (json).existsAsFile();
            entry.held = heldElsewhere (json, entry.tag, mine, own);
        }
        return out;
    }

    static Receipt write (const juce::File& root, const Frozen& data, Held& mine)
    {
        const auto tag = nextTag (root);
        if (! ownTag (tag)) return Receipt::failed;
        const auto json = fileFor (root, tag);
        const auto marker = json.withFileExtension ("ready");
        if (marker.exists() || marker.isSymbolicLink()) return Receipt::failed;
        // Claimed before any result byte exists, so no reader can see this backup unclaimed.
        const auto ownerPath = ownerFile (json);
        if (! storage::write_guard::permitMutation (ownerPath)) return Receipt::failed;
        auto owner = std::make_unique<metric_needle::ChainOwner> (ownerPath);
        if (! owner->acquired()) return Receipt::failed;
        mine[tag] = std::move (owner);
        const auto rc = measure_file::writeNewAuto (&json,
            static_cast<const std::uint8_t*> (data.json.getData()), data.json.getSize(),
            static_cast<const std::uint8_t*> (data.csv.getData()), data.csv.getSize());
        if (rc == KIRIN_MEASURE_FILE_JSON_ONLY) return Receipt::jsonOnly;
       #if defined (KIRIN_MEASURE_RECOVERY_NATIVE_FIXTURE)
        if (rc == KIRIN_MEASURE_FILE_WRITTEN && fixtureObserve) fixtureObserve (FixtureStep::beforeReady, json);
       #endif
        if (rc != KIRIN_MEASURE_FILE_WRITTEN || ! storage::writeText (marker, proof (data), false, false, "\n"))
            return Receipt::failed;
        try
        {
            for (const auto& old : pruneAfterSuccessfulWrite (entries (root, mine), Receipt::both))
            {
                mine.erase (old); // Windows cannot delete a file this worker still holds
                erase (fileFor (root, old));
            }
        }
        catch (...) {} // a committed current backup remains recoverable even if cleanup fails
        return Receipt::both;
    }

    static void operate (Job& job, Completion& done, Held& mine, std::set<std::string>& copied)
    {
       #if defined (KIRIN_MEASURE_RECOVERY_NATIVE_FIXTURE)
        if (job.action == Action::scan && fixtureObserve) fixtureObserve (FixtureStep::scanEntered, {});
       #endif
        // Serialize housekeeping in the dedicated store, only on workers.
        static std::mutex perModule;
        const std::lock_guard<std::mutex> local (perModule);
        juce::InterProcessLock shared ("HyphaMeasureBackupCatalogV1");
        if (! shared.enter (2000)) return;
        struct Releaser { juce::InterProcessLock& lock; ~Releaser() { lock.exit(); } } release{shared};

        const auto root = storeRoot();
        if (root.isSymbolicLink()) return;
        if (job.action == Action::backup)
        {
            if (! storage::write_guard::permitMutation (root) || root.createDirectory().failed()) return;
            done.files = write (root, job.data, mine);
        }
        else if (! root.isDirectory()) return;
        else if (job.action == Action::scan)
        {
            for (const auto& tag : offerable (entries (root, mine, job.own)))
                if (read (fileFor (root, tag))) { done.tag = tag; break; }
        }
        else if (ownTag (job.tag))
        {
            const auto file = fileFor (root, job.tag);
            const auto payload = read (file);
            if (! payload) return;
            if (job.action == Action::discard)
            {
                if (heldElsewhere (file, job.tag, mine, job.own)) return;
                mine.erase (job.tag);
                done.files = erase (file) ? Receipt::both : Receipt::failed;
            }
            else if (job.action == Action::recover)
            {
                // The store lock serialises two windows: once another saved it, or while a live
                // instance holds it, this one writes nothing. Its own copy may be repeated.
                if ((savedMark (file).exists() && copied.count (job.tag) == 0)
                    || heldElsewhere (file, job.tag, mine, job.own)) return;
               #if defined (KIRIN_MEASURE_RECOVERY_NATIVE_FIXTURE)
                if (fixtureObserve) fixtureObserve (FixtureStep::beforeRecoveryInstall, job.destination);
               #endif
                measure_file::WriteDestination output { job.destination, &done.check };
                const auto rc = measure_file::writeAutoAndReceipt (&output,
                    static_cast<const std::uint8_t*> (payload->json.getData()), payload->json.getSize(),
                    static_cast<const std::uint8_t*> (payload->csv.getData()), payload->csv.getSize());
                done.files = rc == KIRIN_MEASURE_FILE_WRITTEN ? Receipt::both
                           : rc == KIRIN_MEASURE_FILE_JSON_ONLY ? Receipt::jsonOnly : Receipt::failed;
                done.destination = job.destination;
                if (done.files == Receipt::both)
                {
                    copied.insert (job.tag);
                    markSaved (payload->json.getData(), payload->json.getSize(),
                               payload->csv.getData(), payload->csv.getSize());
                }
            }
        }
    }

    void run()
    { ::hypha::nameThisThread ("hypha-backup");
        for (;;)
        {
            std::optional<Job> job;
            {
                std::unique_lock<std::mutex> lock (mutex);
                available.wait (lock, [this] { return closing || pending.has_value(); });
                if (! pending) return;
                job.swap (pending);
            }
            Completion done;
            done.action = job->action;
            done.token = job->token;
            done.files = Receipt::failed;
            try { operate (*job, done, held, copiedHere); publishTags(); }
            catch (...)
            {
                if (job->action == Action::recover)
                {
                    done.destination = job->destination;
                    done.check.publicationUncertain = true;
                }
            }
            const std::lock_guard<std::mutex> lock (mutex);
            result.emplace (std::move (done));
        }
    }

    void publishTags()
    {
        std::vector<std::string> next;
        for (const auto& entry : held) next.push_back (entry.first);
        const std::lock_guard<std::mutex> lock (tagsMutex);
        tags = std::move (next);
    }

    std::mutex mutex;
    mutable std::mutex tagsMutex;
    std::vector<std::string> tags;
    std::condition_variable available;
    std::optional<Job> pending;
    std::optional<Completion> result;
    std::thread thread;
    Held held; // worker thread only; released when this worker is destroyed
    std::set<std::string> copiedHere; // worker thread only: tags this window already copied out
    bool occupied {}, closing {};
};
}
