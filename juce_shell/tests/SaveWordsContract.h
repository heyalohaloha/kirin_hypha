#pragma once
// The save sheet and the saved notice say which file opens where, both languages, with no line cut.
// Included by MeasurePanelCheck.h. KIRIN_SAVEWORDS_PANELS writes the pictures.
#include "../src/HyphaMeasureSaveSheet.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "TestTemporaryDirectory.h"
#include <iostream>

namespace hypha::tests
{
inline void verifySaveWords()
{
    using Notice = measure_open::SavedResultNotice;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_SAVEWORDS_PANELS", {});
    const auto dir = temporaryParent().getNonexistentChildFile ("measure-save-words", {}, false);
    KIRIN_REQUIRE (dir.createDirectory().wasOk() || dir.createDirectory().wasOk()); // 同時に流れる試験が親を先に作った時の 2 回目
    const auto name = juce::String ("Hypha-MEASURE-AUTO-20261224-200024.hyphameasure");
    // Never written: the receipt alone is what the notice shows for a finished save.
    const auto inDocuments = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name);
    const auto local = dir.getChildFile (name);
    {
        juce::FileOutputStream stream (local);
        KIRIN_REQUIRE (stream.openedOk() && stream.write ("{}\n", 3));
    }
    measure_file::WriteReceipt receipt;
    receipt.jsonDigest = juce::SHA256 (local);
    const auto squeeze = [] (const juce::String& s) { return s.removeCharacters (" \r\n"); };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        const auto tag = juce::String (lang == i18n::Language::japanese ? "JA" : "EN");
        // The footer line at 100% is 323 px.
        KIRIN_REQUIRE (text_style::shownWidth (monoFont (presentation::forEditor (300, 200), typography::TextRole::action),
                                               measure_file::writeNotice (KIRIN_MEASURE_FILE_STALE, true)) <= 323.0f);
        KIRIN_REQUIRE (i18n::tr (Notice::nameTakenText).getNumBytesAsUTF8() < 256);
        for (const int width : { 300, 900 })
        {
            const std::unique_ptr<observatory::View> heap (new observatory::View (observatory::Role::post));
            auto& view = *heap;
            view.setSize (width, width * 2 / 3);
            view.setVisible (true);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (0);
            view.setMeasurePath (true, false, true);
            measure_face::AutoSnapshot data;
            data.run = 11; data.revision = 4; data.fileToken = 71;
            data.stage = measure_face::SessionStage::complete;
            data.rows.push_back ({ "LOUDNESS", "-16.0 LUFS", {}, {}, {} });
            view.setAutoSnapshot (data);
            view.setMeasureFilePresentation (71);
            const auto render = [&] (const juce::Component& part, const juce::String& stage)
            {
                text_style::ShownTextLog log;
                KIRIN_REQUIRE (view.createComponentSnapshot (view.getLocalBounds()).isValid());
                log.clear();
                const auto image = view.createComponentSnapshot (view.getLocalBounds());
                KIRIN_REQUIRE (view.getLocalBounds().contains (part.getBounds()));
                if (output.isNotEmpty())
                {
                    const auto root = juce::File (output);
                    KIRIN_REQUIRE (root.createDirectory().wasOk());
                    const auto file = root.getChildFile (tag + "-" + juce::String (width) + "-" + stage + ".png");
                    KIRIN_REQUIRE (! file.exists());
                    juce::FileOutputStream stream (file);
                    KIRIN_REQUIRE (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream));
                }
                return log.texts().joinIntoString (" ");
            };
            const auto says = [&] (const juce::String& words, const char* sentence)
            {
                const auto found = squeeze (words).contains (squeeze (i18n::tr (sentence)));
                if (! found) std::cerr << "save words " << tag << width << " missing: " << sentence << " in " << words << '\n';
                KIRIN_REQUIRE (found);
            };
            {
                measure_open::SaveSheet sheet;
                view.addChildComponent (sheet);
                sheet.present (view.getLocalBounds(), inDocuments, true);
                const auto words = render (sheet, "sheet");
                says (words, "Saves 2 files in Documents");
                says (words, "Open .hyphameasure in Kirin OS, .csv in a spreadsheet");
                says (words, "and .csv");
                KIRIN_REQUIRE (squeeze (words).contains (name));
            }
            Notice notice;
            view.addChildComponent (notice);
            notice.anchorWithin (view.getLocalBounds());
            const auto button = [&] (const char* id) { return dynamic_cast<juce::Button*> (notice.findChildWithID (id)); };
            auto* open = button ("measure-open-in-kirin-os");
            auto* close = button ("measure-close-saved-notice");
            auto* where = button ("measure-saved-file-location");
            KIRIN_REQUIRE (open && close && where);
            const auto apart = [&]
            {
                KIRIN_REQUIRE (! where->isVisible() || (! where->getBounds().intersects (close->getBounds())
                    && notice.getLocalBounds().contains (where->getBounds())));
            };
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, true, inDocuments, receipt));
            auto words = render (notice, "saved");
            says (words, Notice::savedAutoText);
            says (words, Notice::resultFileUse);
            says (words, Notice::tableFileUse);
            says (words, "Show in folder:");
            says (words, "Documents");
            KIRIN_REQUIRE (squeeze (words).contains (name));
            apart();
            std::uint64_t ticket = 0;
            notice.onOpen = [&] (const juce::File&, std::uint64_t id) { ticket = id; };
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, true, local, receipt));
            open->onClick();
            KIRIN_REQUIRE (notice.complete (ticket, true) && notice.isVisible() && open->isEnabled() && where->isVisible());
            says (render (notice, "sent"), Notice::sentText);
            apart();
            notice.showRefused();
            KIRIN_REQUIRE (notice.isVisible() && ! open->isVisible() && ! where->isVisible() && close->isVisible());
            says (render (notice, "name-taken"), Notice::nameTakenText);
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_JSON_ONLY, true, local, receipt));
            says (render (notice, "csv-failed"), Notice::savedJsonOnlyActionText);
            apart();
            close->onClick();
            KIRIN_REQUIRE (! notice.isVisible());
        }
    }
    KIRIN_REQUIRE (local.deleteFile() && dir.deleteFile());
}
}
