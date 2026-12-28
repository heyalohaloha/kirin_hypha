#include "../src/MeasureBackupWorker.h"
#include <memory>
#include <chrono>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <cstring>

// The shared install step reports its staged file to the file-worker test; this contract has nothing to check there.
namespace hypha::measure_file { void observeBeforeInstall (const juce::File&, const juce::File&) {} }

namespace
{
using namespace hypha::measure_backup;
using namespace std::chrono;
void require (bool yes, const char* reason)
{
    if (! yes) { std::cerr << reason << '\n'; std::exit (1); }
}

Worker::Frozen sample (unsigned n)
{
    auto data = Worker::Frozen {};
    const auto json = ("{\"backup_fixture_id\":" + std::to_string(n) + "}\n");
    const auto csv = ("fixture\n" + std::to_string(n) + "\n");
    require (Worker::Frozen::captureAuto (&data,
        reinterpret_cast<const std::uint8_t*> (json.data()), json.size(),
        reinterpret_cast<const std::uint8_t*> (csv.data()), csv.size()) == 1, "freeze both buffers");
    return data;
}

template <typename Action>
void enqueue (Action attempt)
{
    const auto deadline = steady_clock::now() + seconds (30);
    while (! attempt())
    {
        require (steady_clock::now() < deadline, "did not enqueue");
        std::this_thread::sleep_for (milliseconds (5));
    }
}

void submit (Worker& worker, unsigned n)
{
    enqueue ([&] { return worker.submit (n, sample(n)); });
}

bool sameBytes (const juce::File& a, const juce::File& b)
{
    juce::MemoryBlock x,y;
    return a.loadFileAsData (x) && b.loadFileAsData (y) && x.getSize()!=0 && x==y;
}

Worker::Completion readWorker (Worker& worker)
{
    const auto deadline = steady_clock::now() + seconds (30);
    while (steady_clock::now() < deadline)
    {
        if (const auto result = worker.take()) return *result;
        std::this_thread::sleep_for (milliseconds (5));
    }
    require (false, "no worker completion");
    return {};
}

#include "N1644BackupIndependenceFixture.h"
}

int main (int argc, char** argv)
{
    // A designated isolated test runner must explicitly supply its own empty
    // fixture and configure the ordinary test-storage setting to exactly it.
    // The real user-data default is never allowed in this fixture.
    const bool independence = argc == 3 && std::strcmp (argv[2], "--independence") == 0;
    if (argc != 2 && ! independence) return 64;
    const auto raw = juce::String::fromUTF8 (argv[1]);
    const auto configured = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_TEST_STORAGE_ROOT", {});
    if (raw != configured || ! juce::File::isAbsolutePath (raw)) return 64;
    const auto supplied = juce::File (raw);
    if (! supplied.isDirectory() || supplied.isSymbolicLink()
        || supplied.getNumberOfChildFiles (juce::File::findFilesAndDirectories) != 0) return 64;
    const auto root = hypha::storage::testPluginDataRoot();
    if (! root || ! root->isAChildOf (supplied) || root->exists()) return 64;
    const auto backups = root->getChildFile ("Measure Backups");
    if (independence)
    {
        if (! hypha::storage::write_guard::enableFromEnvironment()) return 64;
        return verifyRecoveryWorkerIndependence (supplied, backups);
    }

    Worker reader;
    auto first = std::make_unique<Worker>();
    auto& one = *first;
    Worker two;
    submit (one,1);
    submit (two,2);
    const auto a = readWorker (one), b = readWorker (two);
    require (a.action == Worker::Action::backup && b.action == Worker::Action::backup
        && a.token == 1 && b.token == 2 && canRecover (a.files) && canRecover (b.files), "two worker receipts");
    require (backups.findChildFiles (juce::File::findFiles,false,"*.hyphameasure").size()==2, "two separate results");

    for (unsigned k=3; k<=11; ++k)
    {
        submit (one,k);
        require (canRecover (readWorker (one).files), "ordinary one-pair completion");
    }
    const auto resultFiles = backups.findChildFiles (juce::File::findFiles,false,"*.hyphameasure");
    require (resultFiles.size()==10, "retains ten complete pairs");
    require (backups.findChildFiles (juce::File::findFiles,false,"*.ready").size()==10, "retains ten receipt markers");
    // Two owners of one store: while they live, another instance offers and discards nothing of theirs.
    const auto scan = [&] {
        enqueue ([&] { return reader.scan(); });
        const auto done = readWorker (reader);
        require (done.action == Worker::Action::scan, "scan completion");
        return done.tag;
    };
    require (scan().empty(), "a live instance's backup is not offered");
    // The same instance's editor knows what its writing worker holds and may offer those.
    const auto own = one.ownTags();
    require (own.size() >= 9, "the writing worker publishes the tags it holds");
    enqueue ([&] { return reader.scan (own); });
    const auto ownOffer = readWorker (reader).tag;
    require (std::find (own.begin(), own.end(), ownOffer) != own.end(), "an own earlier backup is offered to its instance");
    const auto refused = supplied.getChildFile ("other-window.hyphameasure");
    enqueue ([&] { return reader.recover (ownOffer, refused); });
    require (! canRecover (readWorker (reader).files) && ! refused.exists(), "another window cannot save a held backup");
    const auto pathFor = [&] (const std::string& tag) {
        return backups.getChildFile (juce::String::fromUTF8 (tag.c_str()) + ".hyphameasure");
    };
    std::string newestOfOne;
    for (const auto& file : resultFiles)
    {
        const auto tag = file.getFileNameWithoutExtension().toStdString();
        juce::MemoryBlock bytes;
        require (file.loadFileAsData (bytes), "read a retained backup");
        if (bytes == sample (11).json) newestOfOne = tag;
    }
    require (! newestOfOne.empty(), "the last backup of the first instance");
    enqueue ([&] { return reader.discard (newestOfOne); });
    require (! canRecover (readWorker (reader).files) && pathFor (newestOfOne).existsAsFile(),
             "a live instance's backup is not discarded");

    first.reset(); // its instance ended without saving: what it wrote is now offered
    const auto latest = scan();
    require (latest == newestOfOne, "normal recovery entry");
    const auto original = pathFor (latest);

    // An unclaimed backup (no record of its instance) is kept and not offered.
    const auto claim = original.withFileExtension ("owner");
    require (claim.existsAsFile() && claim.moveFileTo (claim.withFileExtension ("aside")), "move the claim aside");
    require (scan() != latest && original.existsAsFile(), "an unclaimed backup is not offered");
    require (claim.withFileExtension ("aside").moveFileTo (claim), "restore the claim");

    // The normal Save of the same bytes marks the backup, and it is not offered again.
    hypha::measure_file::MeasureFileWorker manual;
    const hypha::measure_file::MeasureFileWorker::Intent intent
        { supplied.getChildFile ("saved-by-user.hyphameasure"), 1, 1, true, false, 11 };
    enqueue ([&] { return manual.submit (intent, sample (11)); });
    require (manual.waitForCompletionForTest(), "normal save finished");
    const auto saved = manual.take();
    require (saved && saved->code == KIRIN_MEASURE_FILE_WRITTEN, "normal save wrote both files");
    require (original.withFileExtension ("saved").existsAsFile() && original.existsAsFile(), "marked and kept");
    const auto next = scan();
    require (! next.empty() && next != latest, "the saved backup is not offered; an unsaved one is");

    // Recovering a copy marks that backup too.
    const auto destination = supplied.getChildFile ("restored.hyphameasure");
    const auto source = pathFor (next);
    enqueue ([&] { return reader.recover (next, destination); });
    const auto restored = readWorker (reader);
    require (canRecover (restored.files) && sameBytes (destination,source), "normal recovered JSON byte content");
    require (sameBytes (destination.withFileExtension ("csv"),source.withFileExtension ("csv")), "normal recovered CSV byte content");
    require (destination.existsAsFile() && source.existsAsFile(), "both copies remain");
    require (scan() != next, "a recovered backup is not offered again");
    // Two windows that were both offered it: only the first writes.
    const auto second = supplied.getChildFile ("second-window.hyphameasure");
    Worker otherWindow;
    enqueue ([&] { return otherWindow.recover (next, second); });
    require (! canRecover (readWorker (otherWindow).files) && ! second.exists()
             && ! second.withFileExtension ("csv").exists(), "the same backup is not saved twice");
    std::cout << "native N1644 positive: separate two workers, eleven-to-ten, scan, standard two-file copy\n";
}
