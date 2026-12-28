#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaFooterActionFont.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

// Every Observatory button shows its whole word: the width of the text it draws fits the box
// paintButton draws it in (bounds reduced by 3 px a side), on every row, at every size, in both
// languages, with the footer on one row or with a status row above it, and with every entry shown.
namespace hypha::tests
{
// The narrow case that was cut in a DAW: POST MEASURE with a notice on its own row. Written only
// when KIRIN_BOTTOMBAR_PICTURES names a folder.
inline void writeFooterButtonPictures()
{
    const auto folder = juce::SystemStats::getEnvironmentVariable ("KIRIN_BOTTOMBAR_PICTURES", {});
    if (folder.isEmpty()) return;
    juce::File (folder).createDirectory();
    constexpr int sizes[][2] { {900,600}, {1200,800} };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const bool japanese = lang == i18n::Language::japanese;
        for (const auto& size : sizes)
        {
            const auto view = std::make_unique<observatory::View> (observatory::Role::post);
            view->setVisible (true);
            view->setSize (size[0], size[1]);
            view->setDomain (observatory::Domain::measure);
            view->setNoteAvailability (true, false);
            view->setLocalBlindEntryEnabled (true);
            view->setChainReadout ("CHAIN LOAD --", false);
            observatory::LiveCompareFooter state;
            state.entrySupported = state.entryEnabled = state.blindAvailable = true;
            view->setLiveCompareFooter (state);
            view->setFeedback (japanese ? juce::String::fromUTF8 (u8"マスターが無音なら「確認 -60 dBFS」を1回押します。")
                                        : juce::String::fromUTF8 (u8"If the master meter is silent, press Check −60 dBFS once."));
            view->resized();
            const auto file = juce::File (folder).getChildFile (juce::String (japanese ? "ja-" : "en-")
                + juce::String (size[0]) + ".png");
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds()), *stream);
        }
    }
}

inline bool verifyFooterButtonWidths()
{
    struct Mode { const char* name; bool recording, active, held, candidate; };
    constexpr Mode modes[] { { "entries", false, false, false, false }, { "recording", true, false, false, false },
                             { "listen", false, true, false, false }, { "A/B", false, true, false, true },
                             { "held", false, false, true, false } };
    constexpr observatory::Domain domains[] { observatory::Domain::level, observatory::Domain::time,
        observatory::Domain::frequency, observatory::Domain::space, observatory::Domain::measure,
        observatory::Domain::reference };
    constexpr int sizes[][2] { {300,200}, {375,250}, {450,300}, {600,400}, {900,600}, {1200,800} };
    writeFooterButtonPictures();
    int failures = 0, seen = 0;
    std::set<juce::String> reported;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        for (const auto role : { observatory::Role::pre, observatory::Role::post })
        for (const auto& size : sizes)
        for (const auto domain : domains)
        for (const auto& mode : modes)
        for (const bool twoRows : { false, true })
        for (const bool guide : { false, true })
        {
            const bool post = role == observatory::Role::post;
            if (! post && (domain == observatory::Domain::reference || mode.active || mode.held || mode.recording))
                continue;
            const auto view = std::make_unique<observatory::View> (role);
            view->setVisible (true);
            view->setSize (size[0], size[1]);
            view->setDomain (domain);
            view->setNoteAvailability (true, mode.recording);
            view->setRecordActive (mode.recording);
            view->setLocalBlindEntryEnabled (post);
            view->setChainReadout ("CHAIN LOAD --", false);
            observatory::LiveCompareFooter state;
            state.entrySupported = state.entryEnabled = state.blindAvailable = post;
            state.active = mode.active;
            state.candidate = mode.candidate;
            state.matched = mode.active;
            state.preGainTenthsDb = mode.active ? -240 : 0;
            state.postHeldTenthsDb = mode.held ? -240 : 0;
            view->setLiveCompareFooter (state);
            if (guide)
                view->setGuide ("MIX CHECK", "Guide", false);
            if (twoRows)
                view->setFeedback ("The master is silent.\nPress the check button once.");
            view->resized();
            const auto walk = [&] (const auto& self, juce::Component& parent) -> void
            {
                for (auto* child : parent.getChildren())
                {
                    if (! child->isVisible()) continue;
                    self (self, *child);
                    auto* button = dynamic_cast<observatory::Button*> (child);
                    if (button == nullptr || button->getWidth() <= 0 || button->drawsOwnShape()) continue;
                    const auto text = button->getButtonText();
                    const auto font = footer_action_font::forText (view->presentationContext(), text);
                    const auto need = text_style::shownWidth (font, text);
                    const auto box = static_cast<float> (button->getWidth() - 6);
                    ++seen;
                    if (need <= box) continue;
                    ++failures;
                    juce::String line;
                    line << (lang == i18n::Language::japanese ? "ja " : "en ") << (post ? "POST " : "PRE ")
                         << size[0] << "x" << size[1] << " domain " << (int) domain << " " << mode.name
                         << (twoRows ? " 2rows" : " 1row") << (guide ? " guide" : "") << " \"" << text << "\" need " << juce::String (need, 1)
                         << " box " << juce::String (box, 0);
                    if (reported.insert (line).second) std::cout << "BUTTONWIDTH " << line << std::endl;
                }
            };
            walk (walk, *view);
            // A widened rail never covers the guide, the status or another button. A running
            // comparison widens its own rail without looking at the guide; that is not checked here.
            std::vector<juce::Component*> footer;
            for (auto* child : view->getChildren())
                if (dynamic_cast<juce::Button*> (child) != nullptr && child->isVisible()
                    && child->getBounds().intersects (view->footerBounds()))
                    footer.push_back (child);
            for (size_t i = 0; ! mode.active && i < footer.size(); ++i)
                for (size_t j = i + 1; j < footer.size(); ++j)
                    if (footer[i]->getBounds().intersects (footer[j]->getBounds()))
                    {
                        ++failures;
                        std::cout << "BUTTONWIDTH overlap " << size[0] << "x" << size[1] << " domain " << (int) domain
                                  << " " << mode.name << (twoRows ? " 2rows" : " 1row") << (guide ? " guide " : " ")
                                  << static_cast<juce::Button*> (footer[i])->getButtonText() << " " << footer[i]->getBounds().toString()
                                  << " / " << static_cast<juce::Button*> (footer[j])->getButtonText() << " " << footer[j]->getBounds().toString() << std::endl;
                    }
        }
    }
    std::cout << "BUTTONWIDTH checked " << seen << " short " << failures << std::endl;
    return failures == 0 && seen > 0;
}
}
