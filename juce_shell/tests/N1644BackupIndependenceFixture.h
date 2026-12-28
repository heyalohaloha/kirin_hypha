// Included by the recovery native fixture. All locations below are child paths of its fresh scratch.
class FixtureGate
{
public:
    void waitOnWorker (const juce::File& file)
    {
        std::unique_lock<std::mutex> lock (mutex);
        atFile = file;
        arrived = true;
        changed.notify_all();
        require (changed.wait_for (lock, seconds (15), [this] { return released; }), "worker fixture gate timed out");
    }
    juce::File waitOnTest()
    {
        std::unique_lock<std::mutex> lock (mutex);
        require (changed.wait_for (lock, seconds (5), [this] { return arrived; }), "never reached the worker fixture gate");
        return atFile;
    }
    void release()
    {
        const std::lock_guard<std::mutex> lock (mutex);
        released = true;
        changed.notify_all();
    }
private:
    std::mutex mutex;
    std::condition_variable changed;
    juce::File atFile;
    bool arrived = false, released = false;
};

FixtureGate beforeMarker, beforeRestoreInstall;
std::atomic<bool> pauseMarker {false}, pauseRestore {false};
juce::WaitableEvent scanEntered;

void observeRecoveryWorker (Worker::FixtureStep step, const juce::File& file)
{
    switch (step)
    {
        case Worker::FixtureStep::scanEntered: scanEntered.signal(); break;
        case Worker::FixtureStep::beforeReady:
            if (pauseMarker.exchange (false)) beforeMarker.waitOnWorker (file);
            break;
        case Worker::FixtureStep::beforeRecoveryInstall:
            if (pauseRestore.exchange (false)) beforeRestoreInstall.waitOnWorker (file);
            break;
    }
}

Worker::Frozen sampleSeal (unsigned revision)
{
    Worker::Frozen data;
    const auto version = std::to_string (revision);
    const auto json = "{\"fixture_run\":77,\"seal\":" + version + "}\n";
    const auto csv = "fixture_run,seal\n77," + version + "\n";
    require (Worker::Frozen::captureAuto (&data,
        reinterpret_cast<const std::uint8_t*> (json.data()), json.size(),
        reinterpret_cast<const std::uint8_t*> (csv.data()), csv.size()) == 1, "freeze ordinary same-run synthetic seals");
    return data;
}

bool matchesSeal (const juce::File& result, unsigned revision)
{
    const auto expected = sampleSeal (revision);
    juce::MemoryBlock json, csv;
    return result.loadFileAsData (json) && result.withFileExtension ("csv").loadFileAsData (csv)
        && json == expected.json && csv == expected.csv;
}

hypha::measure_file::MeasureFileWorker::Completion readManual (hypha::measure_file::MeasureFileWorker& worker)
{
    const auto deadline = steady_clock::now() + seconds (30);
    while (steady_clock::now() < deadline)
    {
        if (auto result = worker.take()) return *result;
        std::this_thread::sleep_for (milliseconds (5));
    }
    require (false, "no normal Save worker completion");
    return {};
}

int verifyRecoveryWorkerIndependence (const juce::File& scratch, const juce::File& backups)
{
    Worker::fixtureObserve = observeRecoveryWorker; // before either worker starts; fixed throughout this single case
    auto live = std::make_unique<Worker>();
    auto& producer = *live;
    Worker reader;
    Worker::Completion seed;
    {
        Worker earlier; // an instance that has since ended
        enqueue ([&] { return earlier.submit (12, sampleSeal (1)); });
        seed = readWorker (earlier);
    }
    require (seed.token == 12 && canRecover (seed.files), "the first ordinary sealed history exists");
    enqueue ([&] { return reader.scan(); });
    const auto first = readWorker (reader);
    require (first.action == Worker::Action::scan && ! first.tag.empty(), "the reader has an actual committed selection");
    const auto fromTag = [&] (const std::string& tag) {
        return backups.getChildFile (juce::String::fromUTF8 (tag.c_str()) + ".hyphameasure");
    };
    const auto older = fromTag (first.tag);
    require (matchesSeal (older, 1) && older.withFileExtension ("ready").existsAsFile(), "older JSON and CSV belong to one receipt");

    scanEntered.reset();
    pauseMarker.store (true);
    enqueue ([&] { return producer.submit (13, sampleSeal (2)); });
    const auto pending = beforeMarker.waitOnTest();
    require (pending != older && pending.getParentDirectory() == backups,
             "second whole pair has its own destination");
    require (matchesSeal (pending, 2) && ! pending.withFileExtension ("ready").exists(), "second pair is not yet published");
    enqueue ([&] { return reader.scan(); });
    require (scanEntered.wait (5000) && ! reader.take(), "second instance entered scan without returning an unfinished pair");
    beforeMarker.release();
    const auto sealed = readWorker (producer);
    const auto scanned = readWorker (reader);
    const auto offered = fromTag (scanned.tag);
    require (sealed.action == Worker::Action::backup && sealed.token == 13 && canRecover (sealed.files)
        && scanned.action == Worker::Action::scan && ! scanned.tag.empty()
        && offered == older && matchesSeal (offered, 1) // the live instance keeps its own to itself
        && offered.withFileExtension ("ready").existsAsFile(),
        "ordinary reader sees one complete receipt, not a mixture");
    std::cout << "N1644 independence: pending pair not offered\n";

    const auto other = scratch.getChildFile ("unrelated fixture library");
    require (hypha::storage::write_guard::permitMutation (other) && other.createDirectory().wasOk(),
             "dedicated sibling fixture location");
    const auto otherOriginal = other.getChildFile (older.getFileName());
    for (const auto& extension : { "hyphameasure", "csv", "ready" })
    {
        const auto destination = otherOriginal.withFileExtension (extension);
        require (hypha::storage::write_guard::permitMutation (destination)
            && older.withFileExtension (extension).copyFileTo (destination),
            "replicate a complete normal receipt into only the separate fixture shelf");
    }
    const auto explicitOld = scratch.getChildFile ("explicit-older-result.hyphameasure");
    enqueue ([&] { return reader.recover (first.tag, explicitOld); });
    require (canRecover (readWorker (reader).files) && matchesSeal (explicitOld, 1)
        && matchesSeal (pending, 2), "select the older actual source without changing the latest pair");

    // Hold an ordinary old-copy operation immediately before its unmodified final writer.
    // A normal Save for the same synthetic run commits a different seal to that one selected name.
    const auto manualPath = scratch.getChildFile ("manual-same-run.hyphameasure");
    pauseRestore.store (true);
    enqueue ([&] { return reader.recover (first.tag, manualPath); });
    require (beforeRestoreInstall.waitOnTest() == manualPath, "normal recovery is in flight before installation");
    hypha::measure_file::MeasureFileWorker manual;
    hypha::measure_file::MeasureFileWorker::Intent intent {manualPath, 1, 1, true, false, 13};
    enqueue ([&] { return manual.submit (intent, sampleSeal (2)); });
    const auto written = readManual (manual);
    require (written.code == KIRIN_MEASURE_FILE_WRITTEN && written.receipt.jsonDigest
        && written.intent.presentation == 13 && matchesSeal (manualPath, 2),
        "manual Save owns the exact seal it received");
    beforeRestoreInstall.release();
    const auto lostRace = readWorker (reader);
    require (lostRace.action == Worker::Action::recover && lostRace.files == Receipt::failed
        && ! lostRace.check.jsonDigest && matchesSeal (manualPath, 2) && matchesSeal (older, 1)
        && matchesSeal (pending, 2),
        "the later copy cannot replace or claim the normal result or either backup");
    const hypha::measure_file::MeasureFileWorker::Intent occupied {explicitOld, 1, 1, true, false, 13};
    enqueue ([&] { return manual.submit (occupied, sampleSeal (2)); });
    const auto alreadyTaken = readManual (manual);
    require (alreadyTaken.code == KIRIN_MEASURE_FILE_IO_FAILED && alreadyTaken.destinationIssue
        && ! alreadyTaken.receipt.jsonDigest && matchesSeal (explicitOld, 1) && matchesSeal (manualPath, 2),
        "normal save reports an already chosen name rather than reusing another result");
    std::cout << "N1644 independence: manual result not replaced\n";

    // Remove only the seed from the dedicated fixture catalog through the ordinary discard command.
    // The sibling shelf remains untouched; the previously issued ordinary entry must not fall back to it.
    enqueue ([&] { return producer.discard (first.tag); });
    require (canRecover (readWorker (producer).files) && ! older.exists() && matchesSeal (otherOriginal, 1),
        "discard of the chosen fixture scope did not touch the separate shelf");
    const auto absent = scratch.getChildFile ("no-fallback.hyphameasure");
    enqueue ([&] { return reader.recover (first.tag, absent); });
    const auto declined = readWorker (reader);
    require (declined.files == Receipt::failed && ! declined.check.jsonDigest && ! absent.exists()
        && ! absent.withFileExtension ("csv").exists() && matchesSeal (otherOriginal, 1),
        "old selected entry does not fall back to the sibling shelf");
    live.reset();
    // The normal Save above wrote exactly the pending seal: it stays in the catalog, marked, and is not offered.
    enqueue ([&] { return reader.scan(); });
    require (readWorker (reader).tag.empty() && pending.withFileExtension ("saved").existsAsFile()
        && matchesSeal (pending, 2), "the saved pair is kept and not offered again");
    std::cout << "N1644 independence: separate history shelf\n";
    return 0;
}
