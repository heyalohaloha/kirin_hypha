#pragma once
// A real QUICK run (Bitwig, 2026-12-23). On every page, at three sizes and in both
// languages, pressing a card opens - in the view and in the processor - the
// measurement whose value that card shows; a card without one opens nothing and
// shows no pressing hand. The stereo takes are not rebuilt (their raw columns are
// not in the saved file), so that card is pressed only as a read-only one.
#include "AutoListKeptCases.h"
#include "MeasureAutoRealRun1223.h"
#include "../src/HyphaLanguage.h"

void verifyAutoCardsOpenWhatTheyShow()
{
    using namespace hypha::measure_face;
    using hypha::i18n::Language;
    const juce::String out (std::getenv ("KIRIN_HYPHA_SIGSAVE_OUT"));
    int opened = 0, inert = 0;
    for (const auto language : { Language::english, Language::japanese })
        for (const int width : { 900, 750, 600 })
        {
            const hypha::i18n::ScopedLanguage scope (language);
            AutoListKeptRig rig (SessionStage::complete, "PARTIAL 3");
            auto run = hypha::tests::real_run_1223::view();
            run.run = run.autoObservedRun = 5;
            run.fileToken = 9;
            LiveTimingFixtureAccess::showAutoList (*rig.post, run, {});
            rig.view->setBounds (0, 0, width, width * 2 / 3);
            rig.poll();
            auto* surface = rig.view->findChildWithID ("measure-auto-inventory");
            auto* next = dynamic_cast<juce::Button*> (rig.view->findChildWithID ("measure-results-next"));
            require (surface != nullptr && next != nullptr, "result cards and pager");
            auto shownList = rig.list();
            // The view names the largest tone on the AMPLITUDE card (B-12888): that is the card pressed.
            hypha::measure_face::response_hero::nameLargestTone (shownList);
            const auto rows = shownList.rows;
            const MeasureLayout layout = MeasureLayout (surface->getBounds()).inventory (rows.size());
            const int size = layout.pageSize();
            const int pages = (int (rows.size()) + size - 1) / size;
            for (int page = 0; page < pages; ++page)
            {
                for (int turn = 0; turn < pages && next->getTitle().upToFirstOccurrenceOf (" ", false, false).getIntValue() != page + 1; ++turn)
                    next->onClick();
                if (out.isNotEmpty())
                {
                    const juce::File file (juce::File (out).getChildFile (juce::String (language == Language::japanese ? "ja" : "en")
                        + "-cards-" + juce::String (width) + "-" + juce::String (page + 1) + ".png"));
                    file.deleteFile();
                    juce::FileOutputStream stream (file);
                    juce::PNGImageFormat().writeImageToStream (rig.view->createComponentSnapshot (rig.view->getLocalBounds()), stream);
                }
                const int count = juce::jmin (size, int (rows.size()) - page * size);
                for (int i = 0; i < count; ++i)
                {
                    for (int turn = 0; turn < pages && next->getTitle().upToFirstOccurrenceOf (" ", false, false).getIntValue() != page + 1; ++turn)
                        next->onClick();
                    const auto& row = rows[std::size_t (page * size + i)];
                    const auto kept = rig.list();
                    const bool offers = row.reading.isNotEmpty() && kept.lookup (row.origin) != nullptr;
                    const auto before = rig.view->selectedSignal().origin;
                    const auto at = (layout.row (i, count).getCentre() - surface->getPosition()).toFloat();
                    const auto now = juce::Time::getCurrentTime();
                    const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), at,
                        juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0.f, 0.f, 0.f, 0.f, 0.f,
                        surface, surface, now, at, now, 1, false);
                    surface->mouseMove (event);
                    require ((surface->getMouseCursor() == juce::MouseCursor (juce::MouseCursor::PointingHandCursor)) == offers,
                             "only a card that opens something shows the pressing hand");
                    surface->mouseDown (event);
                    surface->mouseUp (event);
                    rig.poll();
                    const bool moved = rig.post->measureModePreference() == 2u;
                    const auto after = rig.view->selectedSignal().origin;
                    if (moved != offers || (offers && ! (after == row.origin)) || (! offers && ! (after == before)))
                    {
                        std::cerr << width << (language == Language::japanese ? " ja " : " en ") << "page " << page << " row " << i
                                  << " " << row.title << " | " << row.reading << " | offers " << offers << " moved " << moved
                                  << " wanted " << row.origin.ordinal << " got " << after.ordinal << "\n";
                        require (false, "a card opens the measurement it shows");
                    }
                    offers ? ++opened : ++inert;
                    rig.view->restoreMeasureMode (0);
                    rig.post->setMeasureModePreference (0);
                    rig.poll();
                }
            }
        }
    require (opened > 0 && inert > 0, "both kinds of card were pressed");
    std::cout << "AUTO cards open what they show PASS: " << opened << " opened, " << inert << " read-only\n";
}
