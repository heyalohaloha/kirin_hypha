#pragma once

#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"
#include "HyphaRecordBindingNotice.h"
#include "HyphaPreProcessingNotice.h"
#include "HyphaComparisonNotices.h"
#include "HyphaQueuedStartText.h"

namespace hypha::footer_notice_font
{
inline const juce::String monoStereoOnlyNotice =
    "This view uses mono or stereo. In the DAW, insert Hypha on a track with the same mono or stereo input and output.";
// H769 recovery text is presentation only: preserve each distinct save/backup fact and action.
inline bool measureRecoveryNotice (const juce::String& text)
{
    for (const auto* key : { "Saved .hyphameasure, not .csv. Press Save result to save both.",
                             "JSON copy saved; no CSV. Copy with a new name.",
                             "Neither file was saved. Choose another writable folder with free space.",
                             "The result was not saved. Choose another writable folder with free space.",
                             "The SOUND result was not saved. Choose another writable folder with free space.",
                             "Measurement backup could not be confirmed. Save the result to another writable folder." })
        if (text == key || text == i18n::tr (key)) return true;
    return false;
}
inline bool oneStepRecoveryNotice (const juce::String& text)
{
    return measureRecoveryNotice (text) || text.endsWith ("\nConnect from Kirin OS") || text.endsWith ("\nSave measurement image (PNG only)")
        || text.endsWith ("Check folder access and free space.");
}
// H788: exact keys, not wording patterns. A change of a producer or a translation cannot
// silently remove the wrapping contract (scripts/w2_h788_r2.test.mjs compares every source).
inline bool isRecoveryNotice (const juce::String& text)
{
    static constexpr const char* keys[] = {
        "Image not ready. MENU: Save measurement image (PNG only).",
        "Image not saved. Save again to another folder.",
        "Folder unavailable. Save again to another folder.",
        "File not replaced. Save again with another name.",
        "Work connection changed. Not attached; save from MENU.",
        "Work unavailable. Not attached; save from MENU.",
        "Not attached to Work. Save it from MENU instead.",
        "A span unchanged. Open A span again.",
        "Version unchanged. Open V Version again.",
        "CHECK SET unchanged. Open CHECK SET again.",
        "Check unchanged. Open Check again.",
        "Reference unchanged. Open B Source again.",
        "Cue unchanged. Open Cue again.",
    };
    for (const auto* key : keys) if (text == key) return true;
    return false;
}
inline bool needsTwoLineNotice (const juce::String& text)
{
    return isRecoveryNotice (text) || oneStepRecoveryNotice (text) || text.containsChar ('\n') || text == "Could not confirm whether this PRE is in use. Select it again."
        || text == "PRE is no longer available. Open the PRE list again." // Japanese is 315 px, over the 270 px line (v11)
        || text == "No Guide received from Kirin OS. Check Guide in Kirin OS." // both languages exceed one line at 300 x 200
        || text == "C is active or queued. Press A before starting Blind Compare."
        || text == "An audition is active or queued. Press A before starting Blind Compare."
        || text == "All Stop could not be confirmed. Check POSTs still recording."
        || text == "Nothing to stop here now. If it continues, stop it on POST."
        || text == monoStereoOnlyNotice;
}
// How many lines a notice that needs more than one may take: the mono / stereo instruction is three sentences long.
inline int noticeLines (const presentation::Context& context, const juce::String& text) noexcept
{
    return isRecoveryNotice (text) ? (context.logicalWidth < 450 ? 3 : 2)
        : oneStepRecoveryNotice (text) ? 4 : text == monoStereoOnlyNotice ? 3 : 2;
}

// Local measurement confirmations are prose, not tabular measurements.
inline bool usesMeasureProse (const juce::String& text)
{
    return measureRecoveryNotice (text) || text == "Measurement result saved locally" || text == "AUTO saved as JSON and CSV"
        || text == "JSON saved. CSV could not be saved.";
}

// Only a sentence that exceeds its existing slot uses the smaller, established legend size.
// Short notices and the footer's LIVE / HOLD / CHAIN LOAD keep the buttons' action size.
inline typography::TextRole roleForText (const presentation::Context& context,
                                        const juce::String& text, int availableWidth)
{
    const bool readable = isRecoveryNotice (text) || measureRecoveryNotice (text) || text == "Cannot write to folder. Check access." || text == "2MIX has no DRUM; showing TIME / HISTORY"
        || text == record_ui::wavWaiting || text == live_compare_ui::tailOfflineNotice || text == live_compare_ui::tailBypassNotice
        || text == record_ui::wavWaitingShort || text == live_compare_ui::preProcessingNotice
        || text.startsWith ("Waiting up to 10 s, then ")
        || text == comparison_ui::beforeRealtimeBounce || text == comparison_ui::endThenRetry;
    // Compared in the size it would be drawn in: a notice that only just fits is not drawn past its room.
    const auto role = readable ? typography::TextRole::noticeBody : typography::TextRole::action;
    const auto larger = usesMeasureProse (text) ? labelFont (context, role) : monoFont (context, role);
    const bool compact = text.containsChar ('\n') || text_style::shownWidth (larger, text) > static_cast<float> (availableWidth);
    if (readable) return compact ? typography::TextRole::noticeCompact : typography::TextRole::noticeBody;
    return compact ? typography::TextRole::legend : typography::TextRole::action;
}

inline juce::Font fontForText (const presentation::Context& context, const juce::String& text, int width)
{
    const auto role = roleForText (context, text, width);
    auto font = usesMeasureProse (text) ? labelFont (context, role) : monoFont (context, role);
    if (isRecoveryNotice (text))
        while (font.getHeight() > 14.0f && text_style::shownWrappedLineCount (text, font, width) > noticeLines (context, text))
            font = labelFont (font, juce::jmax (14.0f, font.getHeight() - 1.0f));
    return font;
}

// Layout and paint share the same localized font and wrapping rules. Only a slot that has
// actually reserved the full height wraps; other surfaces keep their established single line.
inline int wrappedHeight (const presentation::Context& context, const juce::String& text, int width)
{
    const auto font = fontForText (context, text, width);
    const auto height = juce::roundToInt (std::ceil (text_style::shownWrappedHeight (text, font, juce::jmax (1, width))));
    // A narrower slot than any supported size: keep the geometry bounded (tooltip and AX keep the words).
    if (isRecoveryNotice (text) && text_style::shownWrappedLineCount (text, font, width) > noticeLines (context, text))
        return juce::jmin (height, juce::roundToInt (std::ceil (font.getHeight())));
    return height;
}

// A sentence with a short form is never cut: the short form is drawn where the whole one has no room.
inline juce::String textFor (const presentation::Context& context, const juce::String& notice, juce::Rectangle<int> room)
{
    const bool whole = notice != record_ui::wavWaiting
        || text_style::shownWidth (fontForText (context, notice, room.getWidth()), notice) <= room.getWidth()
        || wrappedHeight (context, notice, room.getWidth()) <= room.getHeight();
    if (i18n::current() == i18n::Language::english
        && notice == "POST plays now. Check the PRE in PAIR, then MENU > LISTEN."
        && text_style::shownWidth (fontForText (context, notice, room.getWidth()), notice) > room.getWidth())
    {
        // The controls are one path. A wrapped line must never start at the bare > marker.
        const auto grouped = notice.replace (" MENU > LISTEN.", "\nMENU > LISTEN.");
        if (wrappedHeight (context, grouped, room.getWidth()) <= room.getHeight()) return grouped;
    }
    return whole ? notice : juce::String (record_ui::wavWaitingShort);
}

// The row a notice needs to be read on one line: its short form where it has one (0 without a notice).
inline int leastWidth (const presentation::Context& context, const juce::String& notice)
{
    if (notice.isEmpty()) return 0;
    const juce::String least = notice == record_ui::wavWaiting ? juce::String (record_ui::wavWaitingShort) : notice;
    return juce::roundToInt (std::ceil (text_style::shownWidth (fontForText (context, least, 1), least))) + 10;
}

inline void draw (juce::Graphics& g, const presentation::Context& context,
                  const juce::String& notice, juce::Rectangle<int> room)
{
    const auto text = textFor (context, notice, room);
    const auto face = fontForText (context, text, room.getWidth());
    g.setFont (labelFont (face, face.getHeight()));
    const bool linesFit = ! isRecoveryNotice (text)
        || text_style::shownWrappedLineCount (text, face, room.getWidth()) <= noticeLines (context, text);
    if (linesFit && (text.containsChar ('\n') || text_style::shownWidth (g.getCurrentFont(), text) > room.getWidth())
        && wrappedHeight (context, text, room.getWidth()) <= room.getHeight())
        text_style::drawLines (g, text, room, juce::Justification::centredLeft, noticeLines (context, text));
    else
        text_style::drawEllipsized (g, text, room, juce::Justification::centredLeft);
}
}
