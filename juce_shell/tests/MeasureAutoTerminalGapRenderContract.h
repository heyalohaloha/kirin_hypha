#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <memory>

namespace hypha::tests
{
inline bool verifyAutoTerminalGapLabels()
{
    constexpr int sizes[][2] { {300,200}, {600,400}, {900,600}, {904,727} };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        for (const auto& size : sizes)
        {
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->setVisible (true);
            view->setSize (size[0], size[1]);
            view->setDomain (observatory::Domain::measure);
            view->restoreMeasureMode (0);
            view->setMeasurePath (true, false, true);
            measure_face::AutoSnapshot a;
            // Anonymous UI fixture without a file offer, physical input or an admission action.
            a.run = 81; a.revision = 7; a.stage = measure_face::SessionStage::complete;
            a.status = "PARTIAL 8 CPU STATE UNKNOWN COUNT"; a.measured = 381; a.decided = 389;
            for (int i = 0; i < 6; ++i)
                a.rows.push_back ({ measure_face::MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
            view->setAutoSnapshot (a);
            text_style::ShownTextLog log;
            if (! view->createComponentSnapshot (view->getLocalBounds()).isValid()) return false;
            const auto unread = i18n::tr ("Unread items {count}").replace ("{count}", "8");
            const auto visible = log.texts().joinIntoString (" ");
            const bool allUnread = log.texts().contains (unread) || visible.contains (unread + "  /  ");
            if ((! log.texts().contains (i18n::tr ("Measurement finished"))
                  && ! log.texts().contains (i18n::tr ("Finished")))
                || ! allUnread || log.hasOverwideLine (unread)
                || (! visible.contains ("381/389") && ! visible.contains ("381 / 389"))
                || visible.contains (juce::String::fromUTF8 (u8"press Check −60 dBFS once."))
                || visible.contains (juce::String::fromUTF8 ("を1回押します")))
                return false;
        }
    }
    return true;
}
}
