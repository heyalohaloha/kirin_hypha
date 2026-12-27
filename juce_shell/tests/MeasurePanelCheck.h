#pragma once
#include "MeasureOpenLayoutContract.h"
#include <initializer_list>
#include <memory>
#include "TestPathBudget.h"
#include "MeasureResultReadbackCheck.h"
#include "../src/AtomicFile.h"
#include "Owner1700RegressionUi.h"
#include "TestTemporaryDirectory.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaFeedbackStrip.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/signal/ProductLevelSeries.h"
#include "../src/signal/ProductToneGroup.h"
#include "../src/signal/ProductStereoSeries.h"
#include "../src/signal/ProductMeasurementSeries.h"
#include "../src/signal/ProductAutoRows.h"
#include "../src/signal/ProductSpectralSeries.h"
#include "../src/HyphaKirinPopupMenu.h"
#include "AutoResponseHeroCases.h"
namespace hypha::tests
{
#include "MeasurePanelN1687Checks.h"
inline void verifyMeasureLocalWriter()
{
    using ::require;
    const auto showFixtureWrite = [] (auto& notice, std::uint8_t code, bool automatic, const juce::File& path) {
        measure_file::WriteReceipt expected;
        if (path.existsAsFile() && ! path.isSymbolicLink() && path.getSize() > 0
             && path.getSize() <= measure_file::maximumResultBytes)
            expected.jsonDigest = juce::SHA256 (path);
        return notice.showForWrite (code, automatic, path, expected);
    };
    verifyStagedReadback ([] (bool ok) { KIRIN_REQUIRE (ok); });
    // The Rust test checks the complete document. This tests the real JUCE sink
    // separately with a small payload, including preservation of an existing file.
    const auto dir = temporaryParent().getChildFile ("measure-output-" + juce::Uuid().toString());
    KIRIN_REQUIRE (dir.createDirectory().wasOk() || dir.createDirectory().wasOk()); // 同時に流れる試験が親を先に作った時の 2 回目
    const auto unsuffixed = dir.getChildFile ("Hypha-MEASURE-20000101-000000");
    auto legacy = unsuffixed.withFileExtension ("json");
    auto path = measure_file::withResultExtension (unsuffixed);
    KIRIN_REQUIRE (path.hasFileExtension (".hyphameasure"));
    KIRIN_REQUIRE (measure_file::withResultExtension (path) == path);
    KIRIN_REQUIRE (measure_file::withResultExtension (legacy) == legacy);
    auto wrong = path.withFileExtension ("txt");
    const juce::String sample ("{\"schema_version\":1}\n");
    const auto* bytes = reinterpret_cast<const std::uint8_t*> (sample.toRawUTF8());
    const auto size = sample.getNumBytesAsUTF8();
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&wrong, bytes, size) == 0 && ! wrong.exists());
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&legacy, bytes, size) == 0 && ! legacy.exists());
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&path, bytes, size) == KIRIN_MEASURE_FILE_WRITTEN);
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&path, bytes, 1) == 0);
    KIRIN_REQUIRE (path.loadFileAsString() == sample && dir.getNumberOfChildFiles (juce::File::findFiles) == 1);
    using measure_file::soundSaveFailure;
    using measure_file::explicitSoundDestinationIssue;
    KIRIN_REQUIRE (explicitSoundDestinationIssue (juce::File {}) == nullptr); // caller cancellation
    KIRIN_REQUIRE (juce::String (explicitSoundDestinationIssue (wrong))
                   == soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, false, false));
    KIRIN_REQUIRE (juce::String (explicitSoundDestinationIssue (path))
                   == soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, true, true));
    const auto missingFolder = dir.getChildFile ("missing-folder").getChildFile ("result.hyphameasure");
    KIRIN_REQUIRE (juce::String (explicitSoundDestinationIssue (missingFolder))
                   == "The save folder is not available. Choose a different folder. Nothing was saved.");
    const auto fresh = measure_file::withResultExtension (dir.getChildFile ("fresh"));
    KIRIN_REQUIRE (explicitSoundDestinationIssue (fresh) == nullptr && ! fresh.exists());
    using measure_file::explicitResultDestinationIssue;
    KIRIN_REQUIRE (explicitResultDestinationIssue (juce::File {}, true) == nullptr);
    KIRIN_REQUIRE (explicitResultDestinationIssue (fresh, true) == nullptr);
    KIRIN_REQUIRE (explicitResultDestinationIssue (wrong, false) != nullptr);
    KIRIN_REQUIRE (explicitResultDestinationIssue (missingFolder, true) != nullptr);
    KIRIN_REQUIRE (explicitResultDestinationIssue (path, false) != nullptr);
    const auto occupiedCsv = fresh.withFileExtension ("csv");
    KIRIN_REQUIRE (hypha::storage::writeText (occupiedCsv, "do not overwrite the existing CSV"));
    KIRIN_REQUIRE (explicitResultDestinationIssue (fresh, false) == nullptr);
    KIRIN_REQUIRE (juce::String (explicitResultDestinationIssue (fresh, true)).contains ("its CSV already exists"));
    KIRIN_REQUIRE (! fresh.exists() && occupiedCsv.loadFileAsString() == "do not overwrite the existing CSV");
    KIRIN_REQUIRE (path.loadFileAsString() == sample && ! missingFolder.exists());
    KIRIN_REQUIRE (juce::String (soundSaveFailure (KIRIN_MEASURE_FILE_STALE, false, true))
                   == measure_file::soundSaveStale);
    KIRIN_REQUIRE (juce::String (soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, false, false))
                   == "Use the .hyphameasure extension. The SOUND result was not saved.");
    KIRIN_REQUIRE (juce::String (soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, true, path.exists()))
                   == "That name is already in use. Choose another name for the SOUND result.");
    KIRIN_REQUIRE (juce::String (soundSaveFailure (KIRIN_MEASURE_FILE_IO_FAILED, true, false))
                   == "The SOUND result was not saved. Choose another writable folder with free space.");
    auto autoPath = dir.getChildFile ("Hypha-AUTO-20000101-000000.hyphameasure");
    auto autoCsv = autoPath.withFileExtension ("csv");
    const juce::String autoSample ("{\"schema\":\"hypha.auto.v2\"}\n");
    const juce::String csv ("value,unit\n-12,dB\n");
    const auto* autoBytes = reinterpret_cast<const std::uint8_t*> (autoSample.toRawUTF8());
    const auto* csvBytes = reinterpret_cast<const std::uint8_t*> (csv.toRawUTF8());
    const auto writeAutoTo = [&] (juce::File& out)
    {
        return measure_file::writeNewAuto (&out, autoBytes, autoSample.getNumBytesAsUTF8(), csvBytes, csv.getNumBytesAsUTF8());
    };
    KIRIN_REQUIRE (writeAutoTo (legacy) == 0 && ! legacy.exists());
    KIRIN_REQUIRE (writeAutoTo (autoPath) == KIRIN_MEASURE_FILE_WRITTEN);
    KIRIN_REQUIRE (writeAutoTo (autoPath) == 0 && ! autoPath.withFileExtension ("json").exists());
    KIRIN_REQUIRE (autoPath.loadFileAsString() == autoSample && autoCsv.loadFileAsString() == csv);
    // native_path_budget.test.mjs forbids replaceWithText in owned tests: write new fixtures with one stream.
    const auto writeNew = [] (const juce::File& f, const juce::String& text)
    { juce::FileOutputStream s (f); return ! f.getSize() && s.openedOk() && s.writeText (text, false, false, "\n") && (s.flush(), s.getStatus().wasOk()); };
    auto blocked = dir.getChildFile ("existing-csv.hyphameasure");
    auto blockedCsv = blocked.withFileExtension ("csv");
    KIRIN_REQUIRE (writeNew (blockedCsv, "existing companion"));
    KIRIN_REQUIRE (writeAutoTo (blocked) == 0 && ! blocked.exists());
    KIRIN_REQUIRE (blockedCsv.loadFileAsString() == "existing companion");
    // The validly named CSV companion alone is never an alternate result.
    auto unlinkedResult = dir.getChildFile ("missing-with-csv.hyphameasure");
    auto unlinkedCsv = unlinkedResult.withFileExtension ("csv");
    KIRIN_REQUIRE (writeNew (unlinkedCsv, csv));
    KIRIN_REQUIRE (juce::String (measure_file::writeNotice (KIRIN_MEASURE_FILE_JSON_ONLY, true))
                   == "JSON saved. CSV could not be saved.");
    KIRIN_REQUIRE (juce::String (measure_file::writeNotice (KIRIN_MEASURE_FILE_IO_FAILED, true)).contains ("Neither file"));
    KIRIN_REQUIRE (juce::String (measure_file::writeNotice (KIRIN_MEASURE_FILE_IO_FAILED, false)).contains ("free space"));
    KIRIN_REQUIRE (! juce::String (measure_file::writeNotice (KIRIN_MEASURE_FILE_JSON_ONLY, true)).contains ("Neither file"));

    // Render the product notice on its normal POST MEASURE surface with a local
    // fixture, an injected launch, and the existing saved feedback as the before.
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_OPEN_PANELS", {});
    using Notice = measure_open::SavedResultNotice;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (lang);
        for (const auto width : { 300, 900 })
        for (const auto mode : { 0u, 1u, 2u })
        {
            const bool automatic = mode == 0;
            const auto& fileForMode = automatic ? autoPath : path;
            const auto& bytesForMode = automatic ? autoSample : sample;
            const auto* savedText = automatic ? Notice::savedAutoText : Notice::savedText;
            const auto* modeName = automatic ? "AUTO" : mode == 1u ? "SOUND" : "SIGNAL";
            const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
            auto& view = *viewHeap;
            view.setSize (width, width * 2 / 3);
            view.setVisible (true);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (mode);
            view.setMeasurePath (true, false, true);
            if (mode == 1u)
            {
                KirinMeasureSoundView sound {};
                sound.count = 1;
                sound.points[0] = { 0., -20., -16., 4. };
                view.setMeasureSound (sound, {}, "PRE -20.0   POST -16.0 LUFS-M");
                view.setMeasureFilePresentation (71);
            }
            else if (automatic)
            {
                measure_face::AutoSnapshot data;
                data.run = 11; data.revision = 4; data.fileToken = 71;
                data.stage = measure_face::SessionStage::complete;
                data.rows.push_back ({ "LOUDNESS", "-16.0 LUFS", {}, {}, {} });
                view.setAutoSnapshot (data);
                view.setMeasureFilePresentation (71);
            }
            FeedbackStrip baseline;
            baseline.setPresentationContext (presentation::forEditor (width, width * 2 / 3));
            view.addChildComponent (baseline);
            Notice notice;
            view.addChildComponent (notice);
            notice.anchorWithin (view.getLocalBounds());
            auto* open = dynamic_cast<juce::Button*> (notice.findChildWithID ("measure-open-in-kirin-os"));
            auto* close = dynamic_cast<juce::Button*> (notice.findChildWithID ("measure-close-saved-notice"));
            KIRIN_REQUIRE (open && close && ! notice.isVisible());
            int launches = 0;
            std::uint64_t ticket = 0;
            notice.onOpen = [&] (const juce::File& file, std::uint64_t id) {
                KIRIN_REQUIRE (file == fileForMode && file.loadFileAsString() == bytesForMode
                               && file != autoCsv);
                ++launches; ticket = id;
            };
            for (const std::uint8_t refused : std::array<std::uint8_t, 2> { KIRIN_MEASURE_FILE_STALE, 0 })
                KIRIN_REQUIRE (! showFixtureWrite (notice, refused, automatic, fileForMode) && ! notice.isVisible());
            KIRIN_REQUIRE (! showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, automatic, legacy));
            open->onClick();
            KIRIN_REQUIRE (launches == 0);
            const auto render = [&] (const char* stage)
            {
                text_style::ShownTextLog log;
                const auto image = view.createComponentSnapshot (view.getLocalBounds());
                KIRIN_REQUIRE (image.isValid());
                if (mode == 2u && baseline.isVisible())
                    KIRIN_REQUIRE (completeGuidanceAbove (log, i18n::tr ("Getting ready. Keep the DAW stopped.\nThe button turns on when ready."),
                                                          view.getLocalBounds(), baseline.getBounds()));
                if (output.isNotEmpty())
                {
                    const auto root = juce::File (output);
                    KIRIN_REQUIRE (root.createDirectory().wasOk());
                    const auto file = root.getChildFile (juce::String (lang == i18n::Language::japanese ? "JA-" : "EN-")
                                                        + juce::String (width) + "-" + modeName + "-" + stage + ".png");
                    KIRIN_REQUIRE (! file.exists());
                    juce::FileOutputStream stream (file);
                    KIRIN_REQUIRE (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream));
                }
                return log.texts().joinIntoString (" ");
            };
            const auto renderToast = [&] (const char* text, const char* stage)
            {
                view.setFeedback (text);
                baseline.setFeedback (view.feedback());
                baseline.setBounds (baseline.boundsFor (view.statusStripBounds()));
                baseline.setVisible (view.statusStripFolded() && baseline.text().isNotEmpty());
                const auto words = render (stage);
                view.setFeedback ({});
                baseline.setVisible (false);
                return words;
            };
            const auto* writtenToast = measure_file::writeNotice (KIRIN_MEASURE_FILE_WRITTEN, automatic); KIRIN_REQUIRE (renderToast (writtenToast, "before").contains (i18n::tr (writtenToast)));
            if (automatic)
            {
                const auto* partial = measure_file::writeNotice (KIRIN_MEASURE_FILE_JSON_ONLY, true);
                const auto words = renderToast (partial, "csv-unavailable");
                KIRIN_REQUIRE (words.contains (i18n::tr (partial)) && ! notice.isVisible());
            }
            KIRIN_REQUIRE (showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, automatic, fileForMode));
            KIRIN_REQUIRE (notice.isVisible() && open->isVisible() && open->isEnabled());
            KIRIN_REQUIRE (open->getDescription() == i18n::tr (Notice::openBasis));
            KIRIN_REQUIRE (! open->getBounds().intersects (close->getBounds()));
            KIRIN_REQUIRE (view.getLocalBounds().contains (notice.getBounds()));
            const auto saved = render ("saved");
            KIRIN_REQUIRE (saved.contains (i18n::tr (Notice::openText)));
            KIRIN_REQUIRE (saved.removeCharacters (" ").contains (i18n::tr (savedText).removeCharacters (" ")));
            KIRIN_REQUIRE (launches == 0); // A successful save does not launch any app.
            open->onClick();
            open->onClick();
            KIRIN_REQUIRE (launches == 1 && ! open->isEnabled());
            KIRIN_REQUIRE (hypha::unavailable::reasonAt (open) == Notice::openingText);
            KIRIN_REQUIRE (open->getDescription() == i18n::tr (Notice::openBasis));
            KIRIN_REQUIRE (render ("launch-requested").contains (i18n::tr (Notice::openingText)));
            notice.complete (ticket + 1, false);
            KIRIN_REQUIRE (open->isVisible()); // Another request cannot change this notice.
            notice.complete (ticket, false);
            KIRIN_REQUIRE (notice.isVisible() && ! open->isVisible());
            KIRIN_REQUIRE (open->getDescription().isEmpty());
            const auto failed = render ("cannot-open");
            KIRIN_REQUIRE (failed.removeCharacters (" ").contains (i18n::tr (savedText).removeCharacters (" ")));
            KIRIN_REQUIRE (failed.contains (i18n::tr (Notice::launchFailedText)));
            KIRIN_REQUIRE (failed.contains ("Lens") && failed.contains ("Hypha"));
            KIRIN_REQUIRE (failed.contains (lang == i18n::Language::japanese
                                              ? juce::String::fromUTF8 (u8"選択できます。") : juce::String ("result.")));
            close->onClick();
            KIRIN_REQUIRE (! notice.isVisible());
            KIRIN_REQUIRE (showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, automatic, fileForMode));
            open->onClick();
            notice.complete (ticket, true);
            KIRIN_REQUIRE (launches == 2 && notice.isVisible() && open->isEnabled()); // stays until Close
            const auto missing = dir.getChildFile ("missing.hyphameasure");
            KIRIN_REQUIRE (writeNew (missing, sample) && showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, false, missing));
            KIRIN_REQUIRE (missing.deleteFile()); // Writer succeeded; the original disappeared before opening.
            open->onClick();
            KIRIN_REQUIRE (launches == 2 && ! open->isVisible()); // Removed file never reaches platform.
            if (automatic)
            {
                KIRIN_REQUIRE (! showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, true, unlinkedCsv));
                KIRIN_REQUIRE (writeNew (unlinkedResult, autoSample)
                    && showFixtureWrite (notice, KIRIN_MEASURE_FILE_WRITTEN, true, unlinkedResult)
                    && unlinkedResult.deleteFile());
                open->onClick();
                KIRIN_REQUIRE (launches == 2 && ! open->isVisible()
                               && ! unlinkedResult.exists() && unlinkedCsv.loadFileAsString() == csv);
                const auto missingWords = render ("missing-json-only-csv").removeCharacters (" ");
                KIRIN_REQUIRE (missingWords.contains (i18n::tr (Notice::unavailableFileText).removeCharacters (" ")));
                KIRIN_REQUIRE (missingWords.contains (i18n::tr (juce::String::fromUTF8 (Notice::unavailableFileNext)).removeCharacters (" ")));
                KIRIN_REQUIRE (! showFixtureWrite (notice, KIRIN_MEASURE_FILE_JSON_ONLY, true, unlinkedResult));
                KIRIN_REQUIRE (! showFixtureWrite (notice, KIRIN_MEASURE_FILE_JSON_ONLY, false, fileForMode));
                KIRIN_REQUIRE (showFixtureWrite (notice, KIRIN_MEASURE_FILE_JSON_ONLY, true, fileForMode));
                // The two-line title wraps at 300 px and the log joins the lines with a space; compare the words.
                KIRIN_REQUIRE (render ("json-only-written").removeCharacters (" \n")
                                   .contains (i18n::tr (Notice::savedJsonOnlyActionText).removeCharacters (" \n")));
                KIRIN_REQUIRE (launches == 2); // Saving never launches.
                open->onClick(); // Only the owned, still present JSON may launch.
                KIRIN_REQUIRE (launches == 3);
                notice.complete (ticket, true);
            }
        }
    }
    KIRIN_REQUIRE (path.loadFileAsString() == sample && autoPath.loadFileAsString() == autoSample
                   && autoCsv.loadFileAsString() == csv);
    {
        Notice separate;
        separate.anchorWithin ({ 0, 0, 500, 300 });
        auto* open = dynamic_cast<juce::Button*> (separate.findChildWithID ("measure-open-in-kirin-os"));
        KIRIN_REQUIRE (open != nullptr);
        std::vector<std::pair<juce::File, std::uint64_t>> requests;
        separate.onOpen = [&] (const juce::File& file, std::uint64_t ticket) { requests.emplace_back (file, ticket); };
        KIRIN_REQUIRE (showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, false, path));
        open->onClick();
        KIRIN_REQUIRE (showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, true, autoPath));
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 2 && requests[0].first == path && requests[1].first == autoPath);
        KIRIN_REQUIRE (! separate.complete (requests[0].second, true));
        KIRIN_REQUIRE (separate.isVisible() && open->isVisible() && ! open->isEnabled());
        KIRIN_REQUIRE (separate.complete (requests[1].second, true));
        KIRIN_REQUIRE (separate.isVisible() && open->isEnabled());
        const auto empty = dir.getChildFile ("empty-after-save.hyphameasure");
        KIRIN_REQUIRE (writeNew (empty, sample)
            && showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, false, empty));
        {
            juce::FileOutputStream stream (empty);
            KIRIN_REQUIRE (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk());
        }
        KIRIN_REQUIRE (empty.getSize() == 0);
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 2 && separate.isVisible() && ! open->isVisible());
        text_style::ShownTextLog log;
        auto image = separate.createComponentSnapshot (separate.getLocalBounds());
        KIRIN_REQUIRE (image.isValid() && log.texts().joinIntoString (" ").contains (i18n::tr (Notice::emptyFileText)));
        KIRIN_REQUIRE (! Notice::isOverSize (16 * 1024 * 1024));
        KIRIN_REQUIRE (Notice::isOverSize (16 * 1024 * 1024 + 1));
        const auto changed = dir.getChildFile ("replaced-result.hyphameasure");
        KIRIN_REQUIRE (writeNew (changed, "same-length-A") && showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, false, changed));
        const auto replacement = dir.getChildFile ("swap.hyphameasure");
        KIRIN_REQUIRE (writeNew (replacement, "same-length-B") && replacement.moveFileTo (changed));
        KIRIN_REQUIRE (changed.getSize() == 13 && ! replacement.exists());
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 2 && separate.isVisible() && ! open->isVisible());
        {
            text_style::ShownTextLog changedLog;
            KIRIN_REQUIRE (separate.createComponentSnapshot (separate.getLocalBounds()).isValid());
            KIRIN_REQUIRE (changedLog.texts().joinIntoString (" ").contains (i18n::tr (Notice::changedFileText)));
        }
        KIRIN_REQUIRE (changed.loadFileAsString() == "same-length-B" && changed.deleteFile());
        // A reported positive enum without the writer's original bytes is not
        // confirmation, even when a different readable file now occupies the path.
        const auto readable = dir.getChildFile ("readable-without-receipt.hyphameasure");
        KIRIN_REQUIRE (writeNew (readable, "no-owned-receipt"));
        for (const auto code : { KIRIN_MEASURE_FILE_WRITTEN, KIRIN_MEASURE_FILE_JSON_ONLY })
            KIRIN_REQUIRE (! separate.showForWrite (code, true, readable, {}) && ! separate.isVisible());
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 2 && readable.loadFileAsString() == "no-owned-receipt" && readable.deleteFile());
        // Replace the fixture *after* the writer returns but before its notice is displayed.
        const auto swap = dir.getChildFile ("before-notice.hyphameasure");
        const auto recreated = dir.getChildFile ("same-size-new.hyphameasure");
        const juce::String original ("same-length-A");
        measure_file::WriteReceipt exact;
        measure_file::WriteDestination sink { swap, &exact };
        KIRIN_REQUIRE (measure_file::writeResultAndReceipt (&sink,
            reinterpret_cast<const std::uint8_t*> (original.toRawUTF8()), original.getNumBytesAsUTF8())
            == KIRIN_MEASURE_FILE_WRITTEN && exact.jsonDigest.has_value());
        KIRIN_REQUIRE (writeNew (recreated, "same-length-B") && recreated.moveFileTo (swap));
        KIRIN_REQUIRE (separate.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, false, swap, exact));
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 2 && separate.isVisible() && ! open->isVisible());
        {
            text_style::ShownTextLog changedBeforeNotice;
            KIRIN_REQUIRE (separate.createComponentSnapshot (separate.getLocalBounds()).isValid());
            KIRIN_REQUIRE (changedBeforeNotice.texts().joinIntoString (" ").contains (i18n::tr (Notice::changedFileText)));
        }
        KIRIN_REQUIRE (swap.loadFileAsString() == "same-length-B" && swap.deleteFile());
        const auto fixtureA = dir.getChildFile ("A");
        const auto fixtureB = dir.getChildFile ("B");
        KIRIN_REQUIRE (fixtureA.createDirectory().wasOk() && fixtureB.createDirectory().wasOk());
        const auto name = juce::String::fromUTF8 (u8"測定結果.hyphameasure");
        const auto first = fixtureA.getChildFile (name), second = fixtureB.getChildFile (name);
        KIRIN_REQUIRE (writeNew (first, sample) && writeNew (second, autoSample));
        KIRIN_REQUIRE (showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, false, first));
        open->onClick();
        KIRIN_REQUIRE (showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, true, second));
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 4 && requests[2].first == first && requests[3].first == second);
        KIRIN_REQUIRE (! separate.complete (requests[2].second, false));
        KIRIN_REQUIRE (separate.isVisible() && open->isVisible());
        KIRIN_REQUIRE (separate.complete (requests[3].second, true));
        KIRIN_REQUIRE (separate.isVisible() && first.loadFileAsString() == sample && second.loadFileAsString() == autoSample);
        // A file grew after the successful-save notice; the launch callback
        // must not run or rewrite that file. Temporary local fixture only.
        KIRIN_REQUIRE (showFixtureWrite (separate, KIRIN_MEASURE_FILE_WRITTEN, false, first));
        KIRIN_REQUIRE (first.appendData (juce::MemoryBlock (16 * 1024 * 1024, true).getData(), 16 * 1024 * 1024));
        const auto actualSize = first.getSize();
        KIRIN_REQUIRE (Notice::isOverSize (actualSize));
        open->onClick();
        KIRIN_REQUIRE (requests.size() == 4 && separate.isVisible() && ! open->isVisible()
                       && first.getSize() == actualSize);

    }
    // MEASURE, AUTO json + csv, existing-csv.csv, fresh.csv, missing-with-csv.csv, empty-after-save.
    KIRIN_REQUIRE (dir.getNumberOfChildFiles (juce::File::findFiles) == 7);
    KIRIN_REQUIRE (removeFixtureDirectory (dir));
}

#include "MeasurePanelRenderCases.h"

#include "MeasureAutoCardSourceChecks.h"
inline void verifyAutoInventorySizes()
{
    using ::require;
    using namespace measure_face;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_PANELS", {});
    const auto loud = juce::String::fromUTF8 (u8"ラウドネス");
    const auto reading = juce::String::fromUTF8 (u8"−18.969 LUFS");
    bool allShown = true;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (lang);
        for (const int width : { 300, 375, 450 })
        {
            auto editor = std::make_unique<observatory::View> (observatory::Role::post);
            auto& view = *editor;
            view.setSize (width, width * 2 / 3);
            view.setVisible (true);
            // JUCE builds the accessibility handler only for a component with a window; read the real one.
            view.addToDesktop (juce::ComponentPeer::windowIsTemporary);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (0);
            MeasurePresentation data;
            auto& a = data.automatic;
            a.run = 1; a.revision = 1; a.stage = SessionStage::complete;
            for (int i = 0; i < 6; ++i)
                a.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
            ObservedPoint p;
            auto& s = p.selection;
            s.origin = { 1, 7 }; s.plan = 8; s.sampleRate = 48000;
            s.buffer = 512; s.repeats = 3; s.family = "LOUDNESS";
            s.segments = { { Wave::sine, 1000., 1000., -18., 48000, 1, "L/R" } };
            p.measured = p.coherent = true;
            a.points.push_back (p);
            a.rows.back() = { "LOUDNESS", "-18.969 LUFS", {}, s.origin, {} };
            a.rows.push_back ({ "TRUE PEAK", "-4.875 dBTP", {}, s.origin, {} });
            s.family = "LEVEL x FREQ";
            s.origin.ordinal = 8; s.plan = 9;
            a.points.push_back (p);
            a.decided = a.measured = 2;
            view.setAutoSnapshot (a);
            auto* next = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-results-next"));
            KIRIN_REQUIRE (next && next->isVisible() && next->isEnabled());
            const auto layout = MeasureLayout (view.autoContentBounds()).inventory (a.rows.size());
            KIRIN_REQUIRE (layout.pageSize() == 1);
            data.page = 5;
            for (int i = 0; i < data.page; ++i) next->onClick();
            auto* inventory = view.findChildWithID ("measure-auto-inventory");
            KIRIN_REQUIRE (inventory && inventory->isVisible() && inventory->getWantsKeyboardFocus());
            auto* ax = inventory->getAccessibilityHandler();
            KIRIN_REQUIRE (ax && ax->getTitle().contains (lang == i18n::Language::japanese ? loud : juce::String ("LOUDNESS")));
            KIRIN_REQUIRE (ax->getDescription().contains ("18.969 LUFS")); // actual displayed unit and value
            auto* axValue = ax->getValueInterface();
            KIRIN_REQUIRE (axValue && axValue->isReadOnly() && axValue->getCurrentValueAsString().contains ("18.969 LUFS"));
            axValue->setValueAsString ("99 dB");
            KIRIN_REQUIRE (axValue->getCurrentValueAsString().contains ("18.969 LUFS"));
            KIRIN_REQUIRE (! inventory->keyPressed (juce::KeyPress (juce::KeyPress::tabKey)));
            KIRIN_REQUIRE (inventory->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
            const auto card = layout.row (0, 1);
            const auto centre = card.getCentre().toFloat();
            text_style::ShownTextLog log;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            KIRIN_REQUIRE (image.isValid());
            if (output.isNotEmpty() && width < 450)
            {
                const auto root = juce::File (output).getChildFile ("autosmall");
                KIRIN_REQUIRE (root.createDirectory().wasOk());
                const auto path = root.getChildFile (juce::String (width == 300 ? "100" : "125")
                    + (lang == i18n::Language::japanese ? "-jp.png" : "-en.png"));
                KIRIN_REQUIRE (! path.exists());
                juce::FileOutputStream stream (path);
                KIRIN_REQUIRE (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream));
            }
            // Record both sizes before reporting a missing caption on the unchanged baseline.
            const auto name = log.texts().indexOf (lang == i18n::Language::japanese ? loud : juce::String ("LOUDNESS"));
            const auto value = log.texts().indexOf (reading);
            if (name < 0 || value < 0) { allShown = false; continue; }
            const auto titleBox = log.areas()[std::size_t (name)];
            const auto valueBox = log.areas()[std::size_t (value)];
            KIRIN_REQUIRE (titleBox.getHeight() >= 12.f && valueBox.getHeight() >= 12.f);
            KIRIN_REQUIRE (! titleBox.intersects (valueBox) && ! card.intersects (next->getBounds()));
            KIRIN_REQUIRE (card.toFloat().contains (titleBox) && card.toFloat().contains (valueBox));
            KIRIN_REQUIRE (data.hitTestResult (centre, layout) == a.rows[5].origin);
            KIRIN_REQUIRE (! data.hitTestResult (next->getBounds().getCentre().toFloat(), layout));
            const auto tiny = MeasureLayout ({ 0, 0, 200, 72 }).inventory (a.rows.size());
            KIRIN_REQUIRE (! data.hitTestResult (tiny.row (0, 1).getCentre().toFloat(), tiny));
            // A drawable card must not make a hidden projection selectable.
            auto hidden = layout;
            const auto origin = layout.main.getCentre();
            hidden.chart = { origin.x, origin.y, 0, 0 };
            KIRIN_REQUIRE (! data.hitTestResult (origin.toFloat(), hidden));
            KIRIN_REQUIRE (data.hitTestResult (centre, hidden) == a.rows[5].origin);
            data.page = 0;
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
            data.page = 5;
            a.rows[5].reading.clear();
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
            a.rows[5].reading = reading;
            a.points[0].measured = false;
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
            a.revision++;
            view.setAutoSnapshot (a);
            KIRIN_REQUIRE (! inventory->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
            verifyInventoryReadingAccessibility (view, *inventory, a, lang);
            a.points[0].measured = true;
            a.revision++;
            view.setAutoSnapshot (a);
            KIRIN_REQUIRE (inventory->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
            KIRIN_REQUIRE (! inventory->isVisible()); // existing SIGNAL detail route; normal Start is separate
        }
    }
    KIRIN_REQUIRE (allShown);
}
#include "MeasurePanelResultHistoryFixture.h"
}
