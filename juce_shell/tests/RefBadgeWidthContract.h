#pragma once
#include <memory>
#include "../src/HyphaLuFace.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"
#include <cmath>

namespace hypha::tests
{
template <typename Require>
void verifyRefBadgeWidth (Require require)
{
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage selected (language);
        const auto expected = juce::String::fromUTF8 (u8"REF —"); // the drawn letters, not the call the badge makes
        // These are four actual editor sizes, not a single layout captured at four pixel scales.
        bool sawShort = false;
        for (const auto width : { 300, 450, 600, 900 })
        {
            const std::unique_ptr<observatory::View> editorHeap (new observatory::View(observatory::Role::post));
            auto& editor = *editorHeap;
            editor.setSize (width, width * 2 / 3);
            editor.setDomain (observatory::Domain::time);
            editor.setManualHybridVuVisible (true);
            editor.lu().setCommonFace (false, "VU");
            editor.lu().onReferenceMenu = [] {};
            lu_needle::Facts facts;
            facts.readable = true; facts.zero = lu_needle::Zero::noValue; facts.song = "Synthetic C";
            editor.lu().setFacts (facts);
            editor.setFeedback ("Before a realtime bounce, press END and wait for the level to return");
            const auto& calibration = editor.vuCalibrationAnchor();
            const auto& feedback = editor.feedbackDetailsAnchor();
            auto& badge = editor.lu().referenceControl();
            const auto full = i18n::tr ("REF unmeasured"), shown = badge.getButtonText();
            sawShort |= shown == expected;
            require (editor.hybridVuVisible() && badge.isVisible() && calibration.isVisible() && feedback.isVisible(),
                     "the real VU layout has both adjacent badges at every editor width");
            require ((shown == expected || shown == full) && badge.getTooltip().contains (full)
                      && badge.getTitle().contains (full), "the complete bilingual status and full help survive");
            require (editor.getLocalBounds().contains (badge.getBounds())
                      && !badge.getBounds().intersects (calibration.getBounds())
                      && !badge.getBounds().intersects (feedback.getBounds()),
                     "the REF control lies inside the editor without overlapping either neighbour");
            text_style::ShownTextLog log;
            const auto image = badge.createComponentSnapshot (badge.getLocalBounds(), true, 1.0f);
            require (image.isValid() && log.texts().contains (shown), "the status is drawn in full, not an ellipsis");
        }
        require (sawShort, "the four real widths exercise the short status against a notice");
        for (const auto scale : { 1.0f, 1.5f, 2.0f, 3.0f })
        {
            juce::Component owner;
            owner.setSize (300, 200);
            hybrid_vu::LuFace face (owner);
            face.setCommonFace (false, "VU");
            face.onReferenceMenu = [] {};
            lu_needle::Facts facts;
            facts.readable = true; facts.zero = lu_needle::Zero::noValue; facts.song = "Synthetic C";
            face.setFacts (facts);
            const auto full = face.referenceStatus();
            require (full == i18n::tr ("REF unmeasured"), "no measured value is not a promise of pending");
            auto context = presentation::forEditor (300, 200);
            context.referenceCompact = true;
            auto font = labelFont (context, typography::TextRole::action);
            if (requiresNativeTextFont (full)) font = nativeTextFontLike (font);
            const auto shortRoom = static_cast<int> (std::ceil (font.getStringWidthFloat (expected) + 8.0f));
            auto row = juce::Rectangle<int> (0, 0, 220, 24);
            face.layoutReferenceStatus (row, 24, std::nullopt, 220 - shortRoom);
            auto& badge = face.referenceControl();
            require (badge.getButtonText() == expected && badge.getWidth() <= shortRoom
                     && font.getHeight() >= 12.0f && badge.getTooltip().contains (full),
                     "the narrow bilingual VU shows non-pending text with full hover copy");
            const auto image = badge.createComponentSnapshot (badge.getLocalBounds(), true, scale);
            require (image.isValid() && image.getWidth() == juce::roundToInt (badge.getWidth() * scale)
                     && image.getHeight() == juce::roundToInt (badge.getHeight() * scale),
                     "the real badge paints inside its pixel bounds at 100/150/200/300 percent");
            row = { 0, 0, 220, 24 }; face.layoutReferenceStatus (row, 24);
            require (badge.getButtonText() == full, "normal width retains the full status");
            facts.zero = lu_needle::Zero::noSong;
            face.setFacts (facts);
            row = { 0, 0, 220, 24 }; face.layoutReferenceStatus (row, 24);
            require (badge.getButtonText() == i18n::tr ("REF no song"), "no chosen song does not claim warm-up");
        }
    }
}
}
