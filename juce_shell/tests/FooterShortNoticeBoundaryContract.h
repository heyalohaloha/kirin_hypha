#pragma once
#include <memory>
#include "FooterNoticeContractChecks.h"
#include <stdexcept>

namespace hypha::tests
{
inline void verifyFooterShortNoticeBoundary()
{
    const auto require = [] (bool ok) {
        if (!ok) throw std::runtime_error ("short footer must retain its complete text and bounds");
    };
    require (footer_notice::verifyCompletePaintOracle());
    {
        const i18n::ScopedLanguage scoped (i18n::Language::japanese);
        const juce::String notice ("Could not confirm whether this PRE is in use. Select it again.");
        const auto exact = juce::String::fromUTF8 (u8"このPREが使用中か確認できませんでした。もう一度選択できます。");
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
        auto& view = *viewHeap;
        view.setVisible (true);
        view.setSize (300, 200);
        FeedbackStrip strip;
        strip.setPresentationContext (view.presentationContext());
        strip.setFeedback (notice);
        const auto initial = view.statusStripBounds();
        strip.setBounds (strip.boundsFor (initial));
        require (strip.getBounds().getBottom() == initial.getBottom());
        const auto room = strip.getLocalBounds().reduced (6, 0);
        text_style::ShownTextLog actual;
        const auto image = strip.createComponentSnapshot (strip.getLocalBounds());
        // Wrap only where the sentence does not fit: Windows' Japanese face fits 280 px on one line (12-18).
        const auto font = footer_notice_font::fontForText (view.presentationContext(), notice, room.getWidth());
        const auto lines = text_style::shownWidth (font, notice) <= static_cast<float> (room.getWidth()) ? 1 : 2;
        require (image.isValid() && actual.texts().size() == lines
                 && footer_notice::completePaint (actual, exact, room));
    }
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const int width : { 300, 375, 450, 900 })
        for (const char* recovery : { "Work connection changed. Not attached; save from MENU.",
                                        "Folder unavailable. Save again to another folder.",
                                        "The SOUND result was not saved. Choose another writable folder with free space." })
        {
            FeedbackStrip strip;
            const auto context = presentation::forEditor (width, width * 2 / 3);
            strip.setPresentationContext (context);
            strip.setFeedback (recovery);
            const juce::Rectangle<int> anchor (0, 100, width, 22);
            strip.setBounds (strip.boundsFor (anchor));
            text_style::ShownTextLog actual;
            const auto image = strip.createComponentSnapshot (strip.getLocalBounds());
            const auto room = strip.getLocalBounds().reduced (6, 0);
            require (image.isValid() && footer_notice::completePaint (actual, text_style::shownText (recovery), room));
            require (strip.getTitle() == i18n::tr (recovery) && strip.getTooltip() == i18n::tr (recovery));
        }
        for (const int width : { 300, 375, 450 })
        for (const char* message : { "Copied", "Check delay compensation", "Delay unmeasured",
                                     "Position unconfirmed; POST plays", "AUTO stopped: press MATCH again" })
        {
            const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
            auto& view = *viewHeap;
            view.setVisible (true); view.setSize (width, width * 2 / 3);
            view.setFeedback (message);
            FeedbackStrip strip;
            strip.setBounds (view.statusStripBounds());
            strip.setPresentationContext (view.presentationContext());
            strip.setFeedback (message);
            auto& component = view.statusStripFolded() ? static_cast<juce::Component&> (strip)
                                                       : view.feedbackDetailsAnchor();
            const auto room = component.getLocalBounds().reduced (view.statusStripFolded() ? 6 : 3,
                                                                  view.statusStripFolded() ? 0 : 1);
            const auto expected = text_style::shownText (message);
            text_style::ShownTextLog actual;
            const auto image = component.createComponentSnapshot (component.getLocalBounds());
            // Expected text is independent of the candidate's available width. Ellipsis cannot pass.
            require (image.isValid() && footer_notice::completePaint (actual, expected, room));
            text_style::ShownTextLog missing;
            missing.add (expected.dropLastCharacters (1), room.toFloat());
            require (!footer_notice::completePaint (missing, expected, room));
            text_style::ShownTextLog shortened;
            shortened.add (expected.substring (0, 1) + juce::String::fromUTF8 (u8"…"), room.toFloat());
            require (!footer_notice::completePaint (shortened, expected, room));
            text_style::ShownTextLog outside;
            outside.add (expected, room.toFloat());
            require (!footer_notice::completePaint (outside, expected, room.withWidth (1)));
        }
    }
}
}
