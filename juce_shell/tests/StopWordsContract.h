#pragma once
// Why a stopped measurement stopped, and the next thing to do. With PRE connected no screen
// asks the user to choose PRE; every sentence has both languages and no internal word.
#include "StopWordsRender.h"
#include "../src/measure/AutoEndCopy.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/measure/SignalPartialStatus.h"
#include "../src/HyphaHelpLineText.h"
#include <iostream>

namespace hypha::tests::stop_words
{
inline bool asksToChoosePre (const juce::String& text)
{
    for (const auto* words : { u8"PREを選", u8"PRE を選", u8"Select PRE", u8"select PRE", u8"Choose PRE", u8"choose PRE",
                               u8"select the PRE", u8"Select the PRE",
                               u8"前の Hypha を選", u8"ick the Hypha" })
        if (text.contains (juce::String::fromUTF8 (words))) return true;
    return false;
}
inline bool internalWord (const juce::String& text)
{
    for (const auto* word : { "unread", "callback", "registry", "CPU STATE", "CPU:", "BLOCKED " })
        // "Unread items N" is the header's own plain English, also in the manual.
        if (text.replace ("Unread items", "").containsIgnoreCase (word)) return true;
    return false;
}
inline bool fail (const juce::String& what)
{
    std::cerr << "stop words: " << what << '\n';
    return false;
}

inline bool verify()
{
    using namespace measure_face;
    using Cause = signal_product::wait_cause::Cause;
    const auto squeeze = [] (const juce::String& s) { return s.removeCharacters (" \r\n"); };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        const bool japanese = lang == i18n::Language::japanese;
        const auto please = juce::String::fromUTF8 (u8"ください");
        for (int n = 1; n <= static_cast<int> (Cause::tooManyMuted); ++n)
        {
            const auto cause = static_cast<Cause> (n);
            const auto kind = autoEndKind (cause);
            const auto reason = autoEndReason (kind, japanese);
            const auto button = japanese ? juce::String::fromUTF8 (u8"続きから測定") : juce::String ("Resume");
            for (const bool ready : { false, true })
                for (const bool resumable : { false, true })
                {
                    const auto next = autoEndNextStep (kind, japanese, button, ready, {}, false, resumable);
                    const auto all = reason + "\n" + next + "\n" + signalStopGuidance (static_cast<unsigned> (n), 0, japanese, {});
                    if (asksToChoosePre (all) || internalWord (all) || all.contains (please)) return fail (all);
                    const auto continues = japanese ? juce::String::fromUTF8 (u8"続きから測定できます") : juce::String ("continue from here");
                    if (cause != Cause::userStop && cause != Cause::tooManyMuted
                        && next.contains (continues) != resumable)
                        return fail ("continue: " + next);
                }
        }
        // The waits shown while PRE is connected. Unpaired screens have their own codes.
        for (const auto* code : { "BLOCKED CONTROL", "BLOCKED ADMISSION", "BLOCKED PENDING", "BLOCKED PRE UNAVAILABLE", "BLOCKED PRE NOT RUNNING",
                                  "BLOCKED LOGIC PRE", "BLOCKED PREPARATION LONG" })
            for (const auto& english : { MeasureLayout::blockText (code), MeasureLayout::compactBlockText (code),
                                         MeasureLayout::startBlockText (code), MeasureLayout::autoInventoryBlockText (code) })
            {
                const auto shown = i18n::tr (english);
                if (asksToChoosePre (shown) || internalWord (shown) || shown.contains (please)) return fail (shown);
                if (japanese && shown == english) return fail ("no Japanese: " + english);
            }
        if (! namesNoCause ("BLOCKED CONTROL") || namesNoCause ("BLOCKED PLAYING") || namesNoCause ("BLOCKED NO PRE CHOSEN"))
            return fail ("generic waits");
        for (const auto* code : { "BLOCKED CONTROL", "BLOCKED LOGIC PRE" })
        {
            // The footer line at 100% is 323 px (the test allows 330).
            const auto line = i18n::tr (MeasureLayout::startBlockText (code)).replace ("\n", japanese ? " " : " / ");
            for (const auto& row : juce::StringArray::fromLines (i18n::tr (MeasureLayout::startBlockText (code))))
                if (text_style::shownWidth (monoFont (presentation::forEditor (300, 200), typography::TextRole::action), row) > 330.0f)
                    return fail ("too wide: " + line);
        }
        // The footer after a device-buffer choice: the one question, and the note when it was taken
        // although the stopped blocks arrive larger. One line each, at the widest sizes.
        for (const auto* english : { "Arriving {delivered}. DAW says {chosen}? Choose {chosen} again",
                                     "Audio arrives in {delivered} now." })
        {
            const auto line = i18n::tr (english).replace ("{delivered}", "4096").replace ("{chosen}", "2048");
            if ((japanese && i18n::tr (english) == english) || line.contains (please) || line.contains ("\n")
                || text_style::shownWidth (monoFont (presentation::forEditor (300, 200), typography::TextRole::action), line) > 330.0f)
                return fail ("buffer choice line: " + line);
        }
        for (const auto* status : { "PARTIAL 1  CPU STATE UNKNOWN THREAD", "PARTIAL 1  CPU STATE UNKNOWN BLOCK",
                                    "PARTIAL 2  CPU STATE UNKNOWN COUNT", "PARTIAL 1  CPU STATE UNKNOWN OFFLINE" })
        {
            const auto shown = partialStatusText (status);
            const auto want = i18n::tr (loadTimeKey (loadTimeReason (status)));
            if (shown.isEmpty() || ! shown.contains (want) || internalWord (shown)) return fail (juce::String (status) + " -> " + shown);
        }
    }
    for (const auto& screen : render())
    {
        const i18n::ScopedLanguage scoped (screen.japanese ? i18n::Language::japanese : i18n::Language::english);
        const auto words = squeeze (screen.words);
        if (asksToChoosePre (screen.words) || internalWord (screen.words)) return fail (screen.name + ": " + screen.words);
        const auto says = [&] (const juce::String& sentence)
        { return words.contains (squeeze (sentence)) || fail (screen.name + " misses " + sentence + " in " + screen.words); };
        const auto gap = autoEndReason (AutoEndKind::audioGap, screen.japanese);
        if ((screen.name.startsWith ("1-") || screen.name.startsWith ("2-") || screen.name.startsWith ("6-")) && ! says (gap)) return false;
        if (screen.name.startsWith ("2-") && ! says (screen.japanese ? juce::String::fromUTF8 (u8"続きから測定できます")
                                                                  : juce::String ("continue from here"))) return false;
        if (screen.name.startsWith ("4-") && ! says (i18n::tr (loadTimeKey ("THREAD")))) return false;
    }
    return true;
}
}
