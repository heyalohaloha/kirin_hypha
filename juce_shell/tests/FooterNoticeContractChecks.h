#pragma once
#include <memory>

#include "../src/HyphaFeedbackStrip.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <algorithm>

namespace hypha::tests::footer_notice
{
// A wrapped notice is complete only when all its text, in order, is inside the widget.
// Comparing a single draw call mistakes a valid second line for clipping.
inline bool completePaint (const text_style::ShownTextLog& actual, const juce::String& wanted,
                           juce::Rectangle<int> bounds)
{
    const auto compact = [] (const juce::String& text) { return text.removeCharacters (" \n\r\t"); };
    if (wanted.isEmpty() || compact (actual.texts().joinIntoString ("")) != compact (wanted)) return false;
    return std::all_of (actual.areas().begin(), actual.areas().end(), [&] (const auto& area) {
        return ! area.isEmpty() && bounds.toFloat().expanded (0.5f).contains (area);
    });
}

inline bool verifyCompletePaintOracle()
{
    const auto first = juce::String::fromUTF8 (u8"音源を");
    const auto last = juce::String::fromUTF8 (u8"確認します。");
    const auto expected = first + last;
    text_style::ShownTextLog paint;
    paint.add (first, {0, 0, 100, 16}); paint.add (last, {0, 16, 100, 16});
    if (paint.texts().contains (expected) || ! completePaint (paint, expected, {0, 0, 100, 32})) return false;
    paint.clear(); paint.add (first, {0, 0, 100, 16});
    if (completePaint (paint, expected, {0, 0, 100, 32})) return false;
    paint.clear(); paint.add (expected + juce::String::fromUTF8 (u8"…"), {0, 0, 100, 16});
    if (completePaint (paint, expected, {0, 0, 100, 32})) return false;
    paint.clear(); paint.add (expected, {0, 20, 100, 16});
    return ! completePaint (paint, expected, {0, 0, 100, 32});
}

// Test the actual localized paint, rather than requiring the entire sentence to fit a slot.
inline bool boundedPaint (juce::Component& component, const juce::String& full,
                          const presentation::Context& context, int horizontalInset,
                          int verticalInset)
{
    const auto localized = text_style::shownText (full);
    const auto room = component.getLocalBounds().reduced (horizontalInset, verticalInset);
    const auto contracted = footer_notice_font::fontForText (context, full, room.getWidth());
    const auto font = requiresJapaneseGlyphs (localized) ? nativeTextFontLike (contracted) : contracted;
    const auto expected = text_style::ellipsizedText (localized, font, static_cast<float> (room.getWidth()));
    text_style::ShownTextLog shown;
    const auto image = component.createComponentSnapshot (component.getLocalBounds());
    if (font.getStringWidthFloat (localized) > room.getWidth()
        && footer_notice_font::wrappedHeight (context, full, room.getWidth()) <= room.getHeight())
        return image.isValid() && shown.texts().joinIntoString ("").removeCharacters (" \n\r\t")
            == localized.removeCharacters (" \n\r\t");
    return ! room.isEmpty() && expected.isNotEmpty() && image.isValid()
        && shown.texts().contains (expected)
        && font.getStringWidthFloat (expected) <= room.getWidth() + 0.5f;
}

inline bool retainedInFooter (observatory::View& view, const juce::String& full)
{
    auto* button = dynamic_cast<juce::Button*> (&view.feedbackDetailsAnchor());
    if (button == nullptr || button->getButtonText() != full || button->getTooltip() != i18n::tr (full) // shown language (v33z268)
        || view.feedback() != full || view.getDescription() != i18n::tr (full) || ! button->onClick)
        return false;
    if (full.isEmpty()) return ! button->isVisible();
    int details = 0;
    const auto previous = view.onFeedbackDetails;
    view.onFeedbackDetails = [&details] { ++details; };
    button->onClick();
    view.onFeedbackDetails = previous;
    if (details != 1) return false;
    const auto folded = observatory::footerFolds (view.presentationContext().density);
    if (view.statusStripFolded() != folded || button->isVisible() == folded) return false;
    if (folded)
    {
        FeedbackStrip strip;
        strip.setBounds (view.statusStripBounds());
        strip.setPresentationContext (view.presentationContext());
        strip.setFeedback (full);
        return strip.text() == full && strip.getTitle() == i18n::tr (full) && strip.getTooltip() == i18n::tr (full)
            && boundedPaint (strip, full, view.presentationContext(), 6, 0);
    }
    if (view.statusStripBounds() != view.sessionBounds()
        || view.statusStripBounds().intersects (view.bodyBounds())
        || ! view.sessionBounds().contains (button->getBounds())
        || view.getComponentAt (button->getBounds().getCentre()) != button)
        return false;
    for (const auto* id : { "observatory-live-pre", "observatory-live-post", "observatory-live-end",
                           "observatory-live-return", "observatory-live-match", "observatory-menu" })
        if (const auto* action = view.findChildWithID (id); action != nullptr && action->isVisible()
            && button->getBounds().intersects (action->getBounds())) return false;
    return boundedPaint (*button, full, view.presentationContext(), 3, 1);
}

inline bool guideAndChainNotices()
{
    const juce::String notice ("PRE changed: check PAIR, MENU > LISTEN (POST)");
    const juce::String chain ("CHAIN LOAD 100% / 100%");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        for (const auto preset : observatory::sizePresets)
        {
            const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
            auto& view = *viewHeap; view.setVisible (true);
            view.setSize (preset.width, preset.height);
            view.setGuide ("MASKING 03:18", "3150-3700 HZ", true);
            view.setChainReadout (chain, true);
            view.setFeedback (notice);
            if (! retainedInFooter (view, notice)) return false;
            text_style::ShownTextLog shown;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            if (! image.isValid() || view.chainReadoutForTest() != chain) return false;
            if (! view.statusStripFolded())
            {
                const auto& anchor = view.feedbackDetailsAnchor();
                const auto room = view.sessionBounds().withLeft (anchor.getRight() + 6);
                const auto font = monoFont (view.presentationContext(), typography::TextRole::action);
                const auto shortest = chain.replace (" / ", "/").fromFirstOccurrenceOf ("CHAIN ", false, false);
                const auto fits = text_style::shownWidth (font, shortest) <= room.getWidth();
                if (view.chainReadoutShownForTest() != fits) return false;
                if (fits && ! shown.texts().contains (chain)
                    && ! shown.texts().contains (chain.replace (" / ", "/"))
                    && ! shown.texts().contains (shortest)) return false;
                if (anchor.getWidth() <= 0 || anchor.getBounds().intersects (view.guideBounds())) return false;
            }
            view.setFeedback ({});
            if (view.chainReadoutForTest() != chain) return false;
        }
    }
    return true;
}
}
