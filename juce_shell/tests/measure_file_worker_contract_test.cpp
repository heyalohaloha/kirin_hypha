// Ordinary local filesystem only, no DAW, sound or product store.
#include "../src/HyphaMeasureFileWorker.h"
#include "../src/HyphaMeasureOpenPlatform.h"
#include "TestPathBudget.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <filesystem>

using namespace hypha::measure_file;
static void require (bool b) { if (! b) std::abort(); }

static const auto largeJson = std::string ("{\"pending\":\"") + std::string (1024 * 1024, 'a') + "\"}";

static void checkLargeFile (const juce::File& file)
{
    juce::MemoryBlock actual;
    require (file.loadFileAsData (actual) && actual.getSize() == largeJson.size()
        && std::memcmp (actual.getData(), largeJson.data(), largeJson.size()) == 0);
}

namespace hypha::measure_file
{
static bool observedStage = false;

void observeBeforeInstall (const juce::File& stage, const juce::File& target)
{
    if (target.getFileName() != "visible-only-when-complete.hyphameasure") return;
    require (! target.exists());
    checkLargeFile (stage);
    observedStage = true;
}
}

int main (int argc, char** argv)
{
    using hypha::measure_open::savedNativePath;
    const auto named = u8"Mix space/計測 C.hyphameasure";
    const auto roundTrip = savedNativePath<std::filesystem::path> (
        named, [] (const char* input) { return std::filesystem::u8path (input); });
    require (roundTrip && roundTrip->generic_u8string() == named);
   #if defined (_WIN32)
    // The standard Windows spelling must survive the normal UTF-8 picker bridge.
    const auto saved = u8"C:\\Mix space\\計測 C.hyphameasure";
    const auto decoded = savedNativePath<std::filesystem::path> (
        saved, [] (const char* input) { return std::filesystem::u8path (input); });
    require (decoded && decoded->is_absolute()
             && decoded->filename().u8string() == u8"計測 C.hyphameasure"
             && decoded->generic_u8string() == u8"C:/Mix space/計測 C.hyphameasure");
   #endif
    unsigned calls = 0;
    const auto counted = [&] (const char*) { ++calls; return std::filesystem::path {}; };
    require (! savedNativePath<std::filesystem::path> (nullptr, counted));
    require (! savedNativePath<std::filesystem::path> ("", counted));
    require (calls == 0);
    require (! savedNativePath<std::filesystem::path> (named, counted));
    require (calls == 1);
    require (! savedNativePath<std::filesystem::path> (named, [] (const char*) -> std::filesystem::path
        { throw std::filesystem::filesystem_error ("provider conversion", std::make_error_code (std::errc::illegal_byte_sequence)); }));
    require (! savedNativePath<std::filesystem::path> (named, [] (const char*) -> std::filesystem::path
        { throw std::range_error ("provider conversion"); }));
    require (argc == 1 || argc == 2);
    const auto auditRoot = juce::SystemStats::getEnvironmentVariable ("KIRIN_HYPHA_PATH_BUDGET_ROOT", {});
    // CTest's path-audit fixture places scratch files below its own existing root.
    // A standalone invocation keeps the explicit parent (or its working directory).
    const auto parent = argc == 2 ? juce::File (juce::String::fromUTF8 (argv[1]))
                      : auditRoot.isEmpty() ? juce::File::getCurrentWorkingDirectory() : juce::File (auditRoot);
    require (parent.isDirectory());
    require (auditRoot.isEmpty() || parent == juce::File (auditRoot));
    const auto root = parent.getChildFile ("measure-save-" + juce::Uuid().toString());
    std::error_code ec;
    // No inherited path or existing test result is allowed to become this run's directory.
    require (std::filesystem::create_directory (
        std::filesystem::u8path (root.getFullPathName().toRawUTF8()), ec) && ! ec);
    struct ScratchDirectory
    {
        juce::File owned;
        ~ScratchDirectory() { hypha::tests::removeFixtureDirectory (owned); }
    } scratch {root};
    // The worker is destroyed before its scratch directory: no live IO after cleanup.
    require (root.getNumberOfChildFiles (juce::File::findFiles) == 0);
    const auto names = root.getChildFile ("names");
    require (names.createDirectory().wasOk());
    const auto timestamp = "20000101-010203";
    const auto autoName = defaultMeasureDestination (names, timestamp, 0u);
    const auto soundName = defaultMeasureDestination (names, timestamp, 1u);
    const auto signalName = defaultMeasureDestination (names, timestamp, 2u);
    require (autoName.getFileName() == "Hypha-MEASURE-AUTO-20000101-010203.hyphameasure");
    require (soundName.getFileName() == "Hypha-MEASURE-SOUND-20000101-010203.hyphameasure");
    require (signalName.getFileName() == "Hypha-MEASURE-SIGNAL-20000101-010203.hyphameasure");
    require (defaultMeasureDestination (names, timestamp, 255u) == juce::File {});
    const auto seed = [] (const juce::File& file, const char* text)
    {
        juce::FileOutputStream out (file);
        require (out.openedOk() && out.writeText (text, false, false, nullptr));
    };
    seed (autoName.withFileExtension ("csv"), "existing CSV");
    require (defaultMeasureDestination (names, timestamp, 0u).getFileNameWithoutExtension().endsWith ("-1"));
    seed (soundName, "existing result");
    require (defaultMeasureDestination (names, timestamp, 1u).getFileNameWithoutExtension().endsWith ("-1"));
    require (defaultMeasureDestination (names, timestamp, 2u) == signalName);
    require (autoName.withFileExtension ("csv").loadFileAsString() == "existing CSV"
             && soundName.loadFileAsString() == "existing result");
    MeasureFileWorker worker;
    const auto bytes = reinterpret_cast<const std::uint8_t*> ("{\"verified_fixture\":true}\n");
    const auto csv = reinterpret_cast<const std::uint8_t*> ("column\n1\n");
    const auto n = std::strlen (reinterpret_cast<const char*> (bytes));
    const auto m = std::strlen (reinterpret_cast<const char*> (csv));
    auto take = [&] {
        require (worker.waitForCompletionForTest());
        auto completion = worker.take();
        require (completion.has_value());
        return *completion;
    };
    auto stage = [&] (bool automatic) {
        FrozenMeasureFile snapshot;
        require (automatic ? FrozenMeasureFile::captureAuto (&snapshot, bytes, n, csv, m) == 1
            : FrozenMeasureFile::captureResult (&snapshot, bytes, n) == 1);
        return snapshot;
    };
    require (FrozenMeasureFile::captureResult (nullptr, bytes, n) == 0);
    FrozenMeasureFile bad;
    require (FrozenMeasureFile::captureResult (&bad, bytes, maximumResultBytes+1) == 0);
    require (FrozenMeasureFile::captureAuto (&bad, bytes, n, nullptr, m) == 0);
    const auto sound = root.getChildFile (juce::String::fromUTF8 (u8"計測 🎵 - mix.hyphameasure"));
    auto soundData = stage (false);
    require (root.getNumberOfChildFiles (juce::File::findFiles) == 0);
    require (worker.submit ({sound, 10, 42, false, true}, std::move (soundData)));
    require (! worker.submit ({root.getChildFile ("duplicate.hyphameasure"), 10, 42, false, true}, stage (false)));
    auto outcome = take();
    require (outcome.intent.authority == 42 && outcome.code == KIRIN_MEASURE_FILE_WRITTEN
        && outcome.receipt.jsonDigest.has_value());
    require (sound.getSize() == static_cast<juce::int64> (n));
    require (sound.loadFileAsString() == juce::String::fromUTF8 (reinterpret_cast<const char*> (bytes)));
    const auto autoFile = root.getChildFile ("auto.hyphameasure");
    require (worker.submit ({autoFile, 11, 42, true, false}, stage (true)));
    outcome = take();
    require (outcome.code == KIRIN_MEASURE_FILE_WRITTEN && outcome.receipt.jsonDigest.has_value());
    require (autoFile.withFileExtension ("csv").loadFileAsString() == "column\n1\n");
    require (worker.submit ({autoFile, 11, 42, true, false}, stage (true)));
    outcome = take();
    require (outcome.code == KIRIN_MEASURE_FILE_IO_FAILED
        && outcome.destinationIssue != nullptr && ! outcome.receipt.jsonDigest);
    require (root.getNumberOfChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles) == 3);
    const auto collision = root.getChildFile ("collision.hyphameasure");
    {
        juce::FileOutputStream preexisting (collision.withFileExtension ("csv"));
        require (preexisting.openedOk() && preexisting.writeText ("original CSV", false, false, "\n"));
        preexisting.flush();
        require (preexisting.getStatus().wasOk());
    }
    require (worker.submit ({collision, 11, 42, true, false}, stage (true)));
    outcome = take();
    require (outcome.code == KIRIN_MEASURE_FILE_IO_FAILED && outcome.destinationIssue != nullptr
        && ! collision.exists() && collision.withFileExtension ("csv").loadFileAsString() == "original CSV");
    const auto large = root.getChildFile ("visible-only-when-complete.hyphameasure");
    FrozenMeasureFile largeSnapshot;
    require (FrozenMeasureFile::captureResult (&largeSnapshot,
        reinterpret_cast<const std::uint8_t*> (largeJson.data()), largeJson.size()) == 1);
    require (! large.exists() && worker.submit ({large, 11, 42, false, false}, std::move (largeSnapshot)));
    const auto largeOutcome = take();
    require (largeOutcome.code == KIRIN_MEASURE_FILE_WRITTEN && observedStage);
    checkLargeFile (large);
    const auto retired = root.getChildFile ("retired.hyphameasure");
    require (worker.submit ({retired, 12, 42, false, false}, stage (false)));
    worker.retire();
    require (worker.waitForCompletionForTest());
    require (! worker.take());
    require (! worker.busy()); // no prior receipt; an already-started user save is not undone
    const auto closing = root.getChildFile ("closing.hyphameasure");
    {
        MeasureFileWorker brief; // the window closes right after the destination was confirmed
        require (brief.submit ({closing, 13, 42, false, false}, stage (false)));
    }
    require (closing.getSize() == static_cast<juce::int64> (n));
   #if ! defined (_WIN32)
    // The path taken where neither an exclusive rename nor a hard link exists.
    const auto source = root.getChildFile ("copy-stage");
    seed (source, "complete bytes");
    const auto copied = root.getChildFile ("copied.hyphameasure");
    require (installByExclusiveCopy (source, copied) && copied.loadFileAsString() == "complete bytes"
             && source.loadFileAsString() == "complete bytes");
    seed (root.getChildFile ("taken.hyphameasure"), "somebody else's");
    require (! installByExclusiveCopy (source, root.getChildFile ("taken.hyphameasure"))
             && root.getChildFile ("taken.hyphameasure").loadFileAsString() == "somebody else's"
             && source.existsAsFile());
    require (! installByExclusiveCopy (root.getChildFile ("missing-stage"), root.getChildFile ("nothing.hyphameasure"))
             && ! root.getChildFile ("nothing.hyphameasure").exists());
   #endif
    // A runner may mount such a volume (exFAT) here; the ordinary writers must then succeed on it.
    const auto volume = juce::File::getCurrentWorkingDirectory().getChildFile ("no-link-volume");
    if (volume.isDirectory())
    {
        const auto folder = volume.getChildFile ("measure-" + juce::Uuid().toString());
        require (folder.createDirectory().wasOk());
        const auto one = folder.getChildFile (juce::String::fromUTF8 (u8"計測 one.hyphameasure"));
        require (writeNewMeasureResult (&one, bytes, n) == 1 && one.getSize() == static_cast<juce::int64> (n));
        const auto two = folder.getChildFile ("two.hyphameasure");
        require (writeNewAuto (&two, bytes, n, csv, m) == KIRIN_MEASURE_FILE_WRITTEN
                 && two.withFileExtension ("csv").loadFileAsString() == "column\n1\n");
        require (writeNewAuto (&two, bytes, n, csv, m) == 0 && writeNewMeasureResult (&one, bytes, n) == 0);
        const auto names = folder.findChildFiles (juce::File::findFiles, false, "*");
        int visible = 0;
        for (const auto& file : names) if (! file.getFileName().startsWith ("._")) ++visible;
        require (visible == 3); // no staged sibling is left
        std::cout << "no-link volume: SOUND and AUTO saved, nothing replaced\n";
        require (hypha::tests::removeFixtureDirectory (folder));
    }
    std::cout << "worker save: bounds, frozen-only, duplicate, SOUND, AUTO (JSON/CSV), existing CSV retained, final-only 1 MiB, retired receipt\n";
}
