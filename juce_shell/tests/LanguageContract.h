#pragma once
#include "../src/HyphaFooterNoticeFont.h"
#include "../src/AtomicFile.h"
#include "../src/HyphaTextLookAndFeel.h"
#include "TestTemporaryDirectory.h"
#include "AbsoluteAnalysisHelpContract.h"
#include "JapaneseSentenceContract.h"
#include "JapaneseWordingContract.h"
#include "JapaneseTermsContract.h"
#include "JapanesePhraseContract.h"
#include "AnalysisSlotOwnersContract.h"
#include "ReferenceHeaderFitTest.h"
#include "SignalReasonFitContract.h"
#include "../src/HyphaComparisonPresentation.h"
#include "../src/HyphaHoverHelpPreference.h"
#include "../src/HyphaJapaneseCatalog.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextLookAndFeel.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaUiPreferences.h"
#include "TestPathBudget.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>

// The Japanese screen text (INV-S40): how the catalog is looked up, what it holds, where the
// choice is kept, and that drawing through text_style leaves English exactly as it was while
// Japanese gets a font with its glyphs.
namespace hypha::tests
{
namespace language_contract
{
inline void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "Language contract failed at line " << line << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_LANGUAGE_REQUIRE(expression) \
    hypha::tests::language_contract::require ((expression), #expression, __LINE__)

inline juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }

inline juce::String japanese (const juce::String& english)
{
    return i18n::translate (english, i18n::Language::japanese);
}

inline void verifyLookup()
{
    using i18n::Language;
    KIRIN_LANGUAGE_REQUIRE (japanese ("No song in this set") == utf8 (u8"このセットに曲がありません。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Update check requested") == utf8 (u8"更新確認を依頼しました"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Update check not sent. Try again later") == utf8 (u8"更新確認を依頼できず。後で再実行"));
    const auto held = japanese ("Click to hold; measurement continues. HOST ~ is the window end on the host clock, not project time.");
    KIRIN_LANGUAGE_REQUIRE (held.contains (utf8 (u8"表示を固定")) && held.contains (utf8 (u8"測定は続きます")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Press the app's name to hear it.") == utf8 (u8"アプリ名を押してアプリの音を聴きます"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Could not send the open request to Kirin OS.")
        == utf8 (u8"Kirin OSに開く指示を送れませんでした。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("I/O buffer unconfirmed.\nCheck DAW audio settings.").contains (utf8 (u8"オーディオのバッファを確認していません。")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Check DAW audio settings").contains (utf8 (u8"音声設定")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Run interrupted") == utf8 (u8"途中で停止")); // retain fixed v91 AUTO heading
    KIRIN_LANGUAGE_REQUIRE (japanese ("Save not available.") != japanese ("No results were saved for this attempt."));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Measurement interrupted. Check PRE and POST before measuring again.")
        .contains (utf8 (u8"PREとPOSTを確認")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Use Up and Down. This row is read-only.").contains (utf8 (u8"閲覧のみ")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("I/O buffer unconfirmed. Check the selected output and its buffer in the DAW audio settings. Leave playback stopped. The setting alone does not confirm stopped processing.").contains (utf8 (u8"設定値だけでは停止中の処理は確認できません")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("APP works in 2MIX / Choose 2MIX above").contains (utf8 (u8"上の2MIXを選択")));
    for (const auto* audition : { "C is active or queued. Press A before starting Blind Compare.",
                                  "An audition is active or queued. Press A before starting Blind Compare." })
    {
        KIRIN_LANGUAGE_REQUIRE (japanese (audition).contains (utf8 (u8"切替待ち")));
        KIRIN_LANGUAGE_REQUIRE (japanese (audition).contains (utf8 (u8"Aを押します")));
        KIRIN_LANGUAGE_REQUIRE (i18n::translate (audition, Language::english) == audition);
    }
    KIRIN_LANGUAGE_REQUIRE (japanese ("No audio source is available. Play the app on this computer and try again.").contains (utf8 (u8"このパソコンでアプリの音を再生")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Allow APP audio capture in system settings.").contains (utf8 (u8"システム設定")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Comparison timed out. Start playback.").contains (utf8 (u8"再生")));
    // Existing dynamic placeholder remains localizable, and carries a valid clock value.
    KIRIN_LANGUAGE_REQUIRE (japanese ("Measurement complete at 12:34:56. Play to measure again")
        .contains (utf8 (u8"測定完了 12:34:56")));
    // English is the source and never changes; neither do labels, units and values in Japanese.
    KIRIN_LANGUAGE_REQUIRE (i18n::translate ("WAITING", Language::english) == "WAITING");
    KIRIN_LANGUAGE_REQUIRE (japanese ("WAITING") == utf8 (u8"待機中"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("SAMPLE RATE") == utf8 (u8"未対応レート"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Keep the DAW stopped and active. When SIGNAL is ready, start a new measurement.") == utf8 (u8"DAWの再生は停止したまま、音声処理が動く状態にします。SIGNALの準備ができたら、新しい測定を開始します。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Release SIGNAL output now") == utf8 (u8"今すぐ通常の出力に戻す"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Returning to normal output") == utf8 (u8"通常の出力に戻しています"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Wait for SIGNAL output to return before rendering.") == utf8 (u8"通常の出力に戻ってから書き出します。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("No audio source is available. Play the app on this computer and try again.") == utf8 (u8"比較する音が届いていません。このパソコンでアプリの音を再生し、APPで再選択します。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("No audio from the selected app. Check whether it is playing here or on another device.") == utf8 (u8"選択したアプリの音が届いていません。このパソコンと別の端末のどちらで再生されているか確認します。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Allow APP audio capture in system settings.") == utf8 (u8"システム設定でAPPによるアプリ音の取得を許可します。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Play both. You hear the DAW until matching finishes.") == utf8 (u8"両方を再生します。音量が揃うまではDAWの音が鳴ります。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Both sources detected. Output stays on DAW while matching.") == utf8 (u8"両方の音を確認しました。音量を揃えている間はDAWの音が鳴ります。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Save PRE and POST loudness (LUFS-M) and their difference (LU) from the same 400 ms. No audio or LEVEL session values are saved.") == utf8 (u8"同じ0.4秒のPRE・POSTの音量（LUFS-M）と差（LU）を保存します。音声やLEVELの集計値は保存しません。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Save this SIGNAL result for Kirin OS. No audio is saved.") == utf8 (u8"このSIGNALの測定結果をKirin OSで開ける形で保存します。音声は保存しません。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Save this AUTO result as JSON and CSV. No audio is saved.") == utf8 (u8"このAUTOの測定結果をJSONとCSVに保存します。音声は保存しません。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("LOW DISK SPACE") == utf8 (u8"空き容量わずか"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("NOT ENOUGH DISK SPACE") == utf8 (u8"空き容量不足"));
    for (const auto* kept : { "LEVEL", "MAX TP", "-14.2", "LUFS", "POST", "2MIX", "" })
        KIRIN_LANGUAGE_REQUIRE (japanese (kept) == kept);

    // Values carried by the English stay where Japanese needs them; one that is itself catalog
    // prose is shown translated; the most specific pattern wins.
    KIRIN_LANGUAGE_REQUIRE (japanese ("12 s left") == utf8 (u8"あと 12 秒"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("20 to 250 Hz") == utf8 (u8"20〜250 Hz"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("Drum Attack. Click to switch view.")
                            == utf8 (u8"ドラムのAttack。クリックで表示を切り替えます。"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("POST. Short-term loudness (S): the loudness over 3 seconds, phrase by phrase. "
                                      "Compare sections such as verse and chorus. Showing its maximum "
                                      "since the last Meter Session reset.")
                            == utf8 (u8"POSTのShort-term Loudness（S）：直近3秒の音量。Aメロとサビなど、場面ごとの"
                                     u8"音量を比較します。最後にメーターの集計をリセットしてからの最大値を表示しています。"));
    // Facts joined by " / " or "  ·  " translate one by one, using the Japanese prose separator.
    KIRIN_LANGUAGE_REQUIRE (japanese ("INACTIVE / POST SHARPNESS") == utf8 (u8"入力信号なし ／ POST SHARPNESS"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("BLIND STOPPED / A STAYS AT -3.0 dB / PRESS RETURN TO RESTORE A")
                            == utf8 (u8"Blindを中止 ／ Aは-3.0 dBのままです ／ RETURNでAを元の音量に戻す"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("LOADING B AT PLAYHEAD / KEEP PLAYING")
                            == utf8 (u8"再生位置のBを読み込み中 ／ 再生を継続"));
    KIRIN_LANGUAGE_REQUIRE (japanese (utf8 (u8"Legacy guide  ·  No timed items  ·  Retained"))
                            == utf8 (u8"旧形式のGuide  ·  時刻指定なし  ·  保持"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("ANALYSIS IN USE / POST Kirin") == utf8 (u8"解析を使用中 ／ POST Kirin"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("L / R") == "L / R");
    KIRIN_LANGUAGE_REQUIRE (japanese ("B could not switch at this playhead. A remains live; retry when C is ready.")
                            == utf8 (u8"今はAのまま。Cの準備ができたらBを押し直す"));
    // A detail of several lines translates line by line.
    KIRIN_LANGUAGE_REQUIRE (
        japanese ("ANALYSIS IN USE / POST Kirin\nWaiting for Kirin OS")
        == utf8 (u8"解析を使用中 ／ POST Kirin\nKirin OSを待っています"));
    // Analysis may need a latency report; audition needs a verified audio clock. Keep the
    // two boundaries distinct now that a project certificate can enable measurement alone.
    KIRIN_LANGUAGE_REQUIRE (japanese ("Output timing unverified. See POST sharpness in LIVE.")
        == utf8 (u8"出力時刻は未確認です。POSTのSharpnessはLIVEで確認できます。"));
    for (const auto* english : { "This DAW has no verified audio clock; PRE is unavailable (POST)",
                                 "This DAW has no verified audio clock; PRE is unavailable" })
        KIRIN_LANGUAGE_REQUIRE (i18n::hasTranslation (english)
            && japanese (english).startsWith (utf8 (u8"このDAWではPREの時刻を確認できないため")));
    KIRIN_LANGUAGE_REQUIRE (japanese ("This DAW has no verified audio clock; PRE is unavailable (POST)")
                            == utf8 (u8"このDAWではPREの時刻を確認できないため聴けません（今はPOST）"));
    KIRIN_LANGUAGE_REQUIRE (japanese ("POST plays now. PRE timing cannot be verified from this DAW's audio clock.")
                            == utf8 (u8"今はPOST。このDAWの時計ではPREの時刻を確認できません。"));
    // The comparison states now reach the screen as the Unicode they are written in, so they meet
    // their catalog entries; they used to be read as ASCII and shown garbled.
    const auto bypassed = comparison_presentation::statusText (KIRIN_COMPARISON_STATE_REJECTED,
                                                                KIRIN_COMPARISON_REASON_PRE_BYPASSED);
    KIRIN_LANGUAGE_REQUIRE (bypassed == utf8 (u8"PRE IS OFF — ENABLE PRE TO COMPARE"));
    KIRIN_LANGUAGE_REQUIRE (japanese (bypassed)
                            == utf8 (u8"PREがオフ — PREを有効にして比較"));
    // The current language follows setCurrent; a scope puts the previous one back.
    KIRIN_LANGUAGE_REQUIRE (i18n::current() == Language::english);
    const auto before = i18n::revision();
    {
        const i18n::ScopedLanguage scoped (Language::japanese);
        KIRIN_LANGUAGE_REQUIRE (i18n::tr ("WAITING") == utf8 (u8"待機中"));
        KIRIN_LANGUAGE_REQUIRE (text_style::shownText ("BYPASSED") == utf8 (u8"バイパス中"));
    }
    KIRIN_LANGUAGE_REQUIRE (i18n::current() == Language::english);
    KIRIN_LANGUAGE_REQUIRE (i18n::revision() == before + 2u);
    KIRIN_LANGUAGE_REQUIRE (i18n::tr ("WAITING") == "WAITING");
    for (const auto* system : { "ja", "ja-JP", "ja_JP", "JA-jp" })
        KIRIN_LANGUAGE_REQUIRE (i18n::languageForSystem (system) == Language::japanese);
    for (const auto* system : { "en", "en-US", "", "zh-Hans", "jav" })
        KIRIN_LANGUAGE_REQUIRE (i18n::languageForSystem (system) == Language::english);
}
// A pattern's own English (every value 7) reads as that pattern's Japanese. Patterns are tried in
// order, so a broader one must not take a narrower one's text first (2026-11-12: "%1 MATCHING A ..."
// took "LEVEL MATCHING A ..." and the C page said "LEVELはAに合わせ中").
inline void verifyPatternsReachable()
{
    juce::StringArray taken;
    for (const auto& section : i18n::catalog::sections())
        for (std::size_t index = 0; index < section.count; ++index)
        {
            auto english = utf8 (section.entries[index].english);
            if (! english.contains ("%1")) continue;
            auto expected = utf8 (section.entries[index].japanese)
                .replace ("(", utf8 (u8"（")).replace (")", utf8 (u8"）"));
            if (! expected.startsWith (utf8 (u8"MID：")) && ! expected.startsWith (utf8 (u8"SIDE：")))
                expected = expected.replace (" / ", utf8 (u8" ／ "));
            for (int slot = 1; slot <= 3; ++slot)
            {
                english = english.replace ("%" + juce::String (slot), "7");
                expected = expected.replace ("%" + juce::String (slot), "7");
            }
            if (const auto actual = i18n::translate (english, i18n::Language::japanese); actual != expected)
                taken.add (english + " -> " + actual + " (expected " + expected + ")");
        }
    if (! taken.isEmpty())
        std::cerr << "Patterns not reached by their own English:\n" << taken.joinIntoString ("\n") << '\n';
    KIRIN_LANGUAGE_REQUIRE (taken.isEmpty());
}
// Each entry has Japanese text or an explicitly retained Facts label, preserves the English
// values, and is the only entry for its English.
inline void verifyCatalog()
{
    verifyPatternsReachable();
    std::set<juce::String> seen;
    std::size_t count = 0;
    for (const auto& section : i18n::catalog::sections())
        for (std::size_t index = 0; index < section.count; ++index)
        {
            const auto english = utf8 (section.entries[index].english);
            const auto translation = utf8 (section.entries[index].japanese);
            KIRIN_LANGUAGE_REQUIRE (english.isNotEmpty() && translation.isNotEmpty());
            KIRIN_LANGUAGE_REQUIRE (seen.insert (english).second);
            KIRIN_LANGUAGE_REQUIRE (! requiresJapaneseGlyphs (english));
            // This approved formula localises only the subtraction sign. Keep its exact pair
            // separate from translated prose and from Facts labels retained in English.
            const auto subtractionLabel = english == "A - %1";
            // The graph legend is a formula and unit, identical in both languages.
            const auto graphFormula = english == utf8 (u8"POST − PRE · LU");
            KIRIN_LANGUAGE_REQUIRE (subtractionLabel
                ? translation == utf8 (u8"A − %1")
                : graphFormula ? translation == english
                : requiresJapaneseGlyphs (translation) || translation == "True Peak"
                    || (keptEnglishFactsLabel (english) && translation == english));
            KIRIN_LANGUAGE_REQUIRE (text_style::shownText (translation, text_style::LabelPolicy::fixed) == translation);
            for (int slot = 1; slot <= 3; ++slot)
            {
                const auto placeholder = "%" + juce::String (slot);
                KIRIN_LANGUAGE_REQUIRE (english.contains (placeholder) == translation.contains (placeholder));
            }
            KIRIN_LANGUAGE_REQUIRE (i18n::hasTranslation (english));
            ++count;
        }
    std::cout << "Japanese catalog: " << count << " entries\n";
}
// One-line text fits where its English fits. A status written in capitals is drawn in a fixed
// place; its Japanese takes at most two characters more than its English at 100%. A notice reads
// whole in the one-line strip over the body at 100% (292 px, less its padding).
inline void verifyWidths()
{
    const auto context = presentation::forEditor (300, 200);
    const auto englishFont = monoFont (context, typography::TextRole::status);
    const auto japaneseFont = nativeTextFontLike (englishFont);
    const auto character = japaneseFont.getStringWidthFloat (utf8 (u8"中"));
    auto fits = true;
    for (const auto& section : i18n::catalog::sections())
        for (std::size_t index = 0; index < section.count; ++index)
        {
            const auto english = utf8 (section.entries[index].english);
            const auto translation = utf8 (section.entries[index].japanese);
            if (english == "OPEN REFERENCE")
            {
                reference_text_repairs::verifyOpenReferenceFits(); // adaptive action: actual bounds, not the fixed status cap
                continue;
            }
            // v17 (B-11568) words that sit in adaptive slots, not the fixed one-line strip: RETURN is a footer button
            // whose width comes from its text (placeFooterButtons) and BLIND RESULT is the Blind screen's own heading.
            if (english == "RETURN" || english == "BLIND RESULT")
                continue;
            // 曲の一覧の STATE の欄は出す言葉の幅に合わせて広がる（実際の欄は ReferenceBChartFirstTest が照らす）。
            if (english == "NOT FOUND")
                continue;
            if (translation.containsChar ('\n'))
                continue;
            if (judgedInItsPane (english, translation, fits)) continue;
            const auto width = japaneseFont.getStringWidthFloat (translation);
            const auto notice = juce::String (section.name) == "notices";
            const auto capitals = ! english.containsAnyOf ("abcdefghijklmnopqrstuvwxyz");
            const auto limit = notice ? 270.0f
                             : capitals ? englishFont.getStringWidthFloat (english) + 2.0f * character + 1.0f
                                        : std::numeric_limits<float>::max();
            if (notice && footer_notice_font::needsTwoLineNotice (english))
            {
                const auto expected = english == "Could not confirm whether this PRE is in use. Select it again."
                    ? utf8 (u8"このPREが使用中か確認できませんでした。もう一度選択できます。")
                    : english == "PRE is no longer available. Open the PRE list again."
                    ? utf8 (u8"そのPREは現在使用できません。PREの一覧を開き直します。")
                    : english == "All Stop could not be confirmed. Check POSTs still recording."
                    ? utf8 (u8"すべての録音が停止したことを確認できませんでした。録音中のPOSTを確認します。")
                    : judgedByLinesOnly (english) ? translation // 文は字の試験で見る。ここは行に収まることを見る
                    : english == footer_notice_font::monoStereoOnlyNotice
                    ? utf8 (u8"この画面はモノまたはステレオで使用できます。DAWで入出力が同じモノまたはステレオのトラックにHyphaを挿します。")
                    : english.startsWith ("C is")
                    ? utf8 (u8"Cの試聴中、または切替待ちです。先にAを押します") // v13 (B-11562) wording
                    : utf8 (u8"試聴中、または切替待ちです。先にAを押します");
                const auto lines = text_style::japaneseLines (translation, japaneseFont, limit);
                if (! (translation == expected && lines.size() >= 1 && lines.size() <= std::size_t (footer_notice_font::noticeLines (presentation::forEditor (300, 200), english)) && lines.joinIntoString ({}) == translation))
                    std::cerr << "two-line notice: " << english << " -> " << translation << " lines=" << lines.size() << '\n';
                KIRIN_LANGUAGE_REQUIRE (translation == expected && lines.size() >= 1
                    && lines.size() <= std::size_t (footer_notice_font::noticeLines (presentation::forEditor (300, 200), english))
                    && lines.joinIntoString ({}) == translation);
                for (const auto& line : lines)
                    KIRIN_LANGUAGE_REQUIRE (japaneseFont.getStringWidthFloat (line) <= limit);
                continue;
            }
            if (width > limit)
            {
                std::cerr << "Japanese too wide (" << width << " > " << limit << "): " << english
                          << " -> " << translation << '\n';
                fits = false;
            }
        }
    KIRIN_LANGUAGE_REQUIRE (fits);
}
inline void verifyPreference()
{
    using i18n::Language;
    const auto directory = hypha::tests::temporaryParent()
        .getNonexistentChildFile ("lang", {}, false);
    KIRIN_LANGUAGE_REQUIRE (directory.createDirectory().wasOk());
    const auto file = directory.getChildFile ("ui-preferences.txt");
    {
        // Without a choice the system language decides.
        LanguagePreference japaneseSystem (file, "ja-JP");
        KIRIN_LANGUAGE_REQUIRE (japaneseSystem.language() == Language::japanese);
        LanguagePreference englishSystem (file, "en-US");
        KIRIN_LANGUAGE_REQUIRE (englishSystem.language() == Language::english);
        // A choice made in one binary is read by the other, and wins over the system language.
        KIRIN_LANGUAGE_REQUIRE (japaneseSystem.setLanguage (Language::english));
        LanguagePreference otherBinary (file, "ja-JP");
        KIRIN_LANGUAGE_REQUIRE (otherBinary.language() == Language::english);
        // Hover help and the language share the file without overwriting each other.
        HoverHelpPreference hoverHelp (file);
        KIRIN_LANGUAGE_REQUIRE (hoverHelp.setEnabled (false));
        KIRIN_LANGUAGE_REQUIRE (otherBinary.setLanguage (Language::japanese));
        HoverHelpPreference hoverHelpAgain (file);
        KIRIN_LANGUAGE_REQUIRE (! hoverHelpAgain.isEnabled());
        LanguagePreference englishAgain (file, "en-US");
        KIRIN_LANGUAGE_REQUIRE (englishAgain.language() == Language::japanese);
        KIRIN_LANGUAGE_REQUIRE (ui_preferences::read (file, "show_hover_help") == "0");
        KIRIN_LANGUAGE_REQUIRE (ui_preferences::read (file, "language") == "ja");
        KIRIN_LANGUAGE_REQUIRE (file.loadFileAsString().startsWith ("KIRIN_HYPHA_UI_PREFERENCES_V1\n"));
        // A choice that cannot be saved still holds for the session.
        const auto blocker = directory.getChildFile ("not-a-directory");
        KIRIN_LANGUAGE_REQUIRE (hypha::storage::writeText (blocker, "blocker"));
        LanguagePreference unsaved (blocker.getChildFile ("ui-preferences.txt"), "en-US");
        KIRIN_LANGUAGE_REQUIRE (! unsaved.setLanguage (Language::japanese));
        unsaved.refreshNowForTest();
        KIRIN_LANGUAGE_REQUIRE (unsaved.language() == Language::japanese);
    }
    KIRIN_LANGUAGE_REQUIRE (hypha::tests::removeFixtureDirectory (directory));
}
inline juce::Image drawn (const std::function<void (juce::Graphics&)>& paint)
{
    juce::Image image (juce::Image::ARGB, 240, 40, true);
    juce::Graphics g (image);
    g.setColour (juce::Colours::white);
    paint (g);
    return image;
}
inline bool samePixels (const juce::Image& left, const juce::Image& right)
{
    for (int y = 0; y < left.getHeight(); ++y)
        for (int x = 0; x < left.getWidth(); ++x)
            if (left.getPixelAt (x, y) != right.getPixelAt (x, y))
                return false;
    return true;
}
inline void verifyDrawing()
{
    const auto context = presentation::forEditor (300, 200);
    const juce::Rectangle<int> area { 0, 0, 240, 40 };
    const auto labelled = [&] (juce::Graphics& g) {
        g.setFont (monoFont (context, typography::TextRole::status));
    };
    // English is drawn exactly as Graphics draws it.
    const auto direct = drawn ([&] (juce::Graphics& g) {
        labelled (g);
        g.drawText ("WAITING", area, juce::Justification::centredLeft, true);
    });
    const auto english = drawn ([&] (juce::Graphics& g) {
        labelled (g);
        text_style::drawText (g, "WAITING", area, juce::Justification::centredLeft);
    });
    KIRIN_LANGUAGE_REQUIRE (samePixels (direct, english));
    // Japanese is drawn in the native font at the caller's height, and the caller's font comes
    // back afterwards.
    const i18n::ScopedLanguage scoped (i18n::Language::japanese);
    const auto native = drawn ([&] (juce::Graphics& g) {
        g.setFont (nativeTextFontLike (monoFont (context, typography::TextRole::status)));
        g.drawText (utf8 (u8"待機中"), area, juce::Justification::centredLeft, true);
    });
    const auto translated = drawn ([&] (juce::Graphics& g) {
        labelled (g);
        text_style::drawText (g, "WAITING", area, juce::Justification::centredLeft);
        KIRIN_LANGUAGE_REQUIRE (g.getCurrentFont() == monoFont (context, typography::TextRole::status));
    });
    KIRIN_LANGUAGE_REQUIRE (samePixels (native, translated));
    KIRIN_LANGUAGE_REQUIRE (! samePixels (english, translated));
    KIRIN_LANGUAGE_REQUIRE (std::abs (text_style::shownWidth (monoFont (context, typography::TextRole::status),
                                                              "WAITING")
                                      - nativeTextFontLike (monoFont (context, typography::TextRole::status))
                                            .getStringWidthFloat (utf8 (u8"待機中"))) < 0.01f);
}
// Japanese breaks where Japanese may break: no line starts with closing punctuation, none ends with
// an opening bracket, and a Latin word stays whole.
#include "LanguageLineBreakCases.h"
// JUCE's own label and button text goes through the same translation, sized in the native font.
inline void verifyLookAndFeel()
{
    TextLookAndFeel lookAndFeel;
    juce::TextButton button ("CANCEL");
    button.setLookAndFeel (&lookAndFeel);
    const auto height = 24;
    const auto englishWidth = lookAndFeel.getTextButtonWidthToFitText (button, height);
    juce::LookAndFeel_V4 stock;
    KIRIN_LANGUAGE_REQUIRE (englishWidth == stock.getTextButtonWidthToFitText (button, height));
    {
        const i18n::ScopedLanguage scoped (i18n::Language::japanese);
        const auto font = nativeTextFontLike (lookAndFeel.getTextButtonFont (button, height));
        KIRIN_LANGUAGE_REQUIRE (lookAndFeel.getTextButtonWidthToFitText (button, height)
                                == font.getStringWidth (utf8 (u8"キャンセル")) + height);
    }
    button.setLookAndFeel (nullptr);
    // A label keeps its English; only its drawing changes.
    juce::Label label ({}, "WAITING");
    label.setLookAndFeel (&lookAndFeel);
    label.setFont (monoFont (presentation::forEditor (300, 200), typography::TextRole::status));
    label.setSize (160, 24);
    const auto englishLabel = label.createComponentSnapshot (label.getLocalBounds(), true, 1.0f);
    {
        const i18n::ScopedLanguage scoped (i18n::Language::japanese);
        const auto japaneseLabel = label.createComponentSnapshot (label.getLocalBounds(), true, 1.0f);
        KIRIN_LANGUAGE_REQUIRE (label.getText() == "WAITING");
        KIRIN_LANGUAGE_REQUIRE (! samePixels (englishLabel, japaneseLabel));
    }
    KIRIN_LANGUAGE_REQUIRE (samePixels (englishLabel,
                                        label.createComponentSnapshot (label.getLocalBounds(), true, 1.0f)));
    label.setLookAndFeel (nullptr);
    // Wrapped Japanese keeps the label's vertical justification: set to the top, it starts there.
    juce::Label top ({}, "The comparison is closed. Live output is restored.");
    top.setLookAndFeel (&lookAndFeel);
    top.setJustificationType (juce::Justification::topLeft);
    top.setFont (labelFont (presentation::forEditor (300, 200), typography::TextRole::body));
    top.setColour (juce::Label::textColourId, juce::Colours::white);
    top.setSize (160, 120);
    {
        const i18n::ScopedLanguage scoped (i18n::Language::japanese);
        const auto image = top.createComponentSnapshot (top.getLocalBounds(), true, 1.0f);
        auto firstRow = -1;
        for (int y = 0; y < image.getHeight() && firstRow < 0; ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                if (image.getPixelAt (x, y).getAlpha() > 128) { firstRow = y; break; }
        KIRIN_LANGUAGE_REQUIRE (firstRow >= 0 && firstRow < 12);
    }
    top.setLookAndFeel (nullptr);
}
}
inline void verifyLanguageContract()
{
    // 補助平面の字：CJK 拡張 B の漢字（𠮷）は日本語の font で描き、絵文字など font に無い字は表示だけ「□」にする
    // （macOS の JUCE 7 は別の font の字形番号で描くので 🎧 が全角「４」に見えた。GLYPH/DIAG.md）。値は変えない。
    KIRIN_LANGUAGE_REQUIRE (requiresJapaneseGlyphs (language_contract::utf8 (u8"\U00020BB7")));
    KIRIN_LANGUAGE_REQUIRE (requiresJapaneseGlyphs (language_contract::utf8 (u8"\U00020BB7 Mix")) && ! requiresJapaneseGlyphs ("Mix"));
    KIRIN_LANGUAGE_REQUIRE (text_style::shownText (language_contract::utf8 (u8"A\U0001F3A7B"), text_style::LabelPolicy::fixed) == language_contract::utf8 (u8"A\u25A1B"));
    KIRIN_LANGUAGE_REQUIRE (text_style::shownText (language_contract::utf8 (u8"\U00020BB7 Mix"), text_style::LabelPolicy::fixed) == language_contract::utf8 (u8"\U00020BB7 Mix"));
    KIRIN_LANGUAGE_REQUIRE (text_style::shownText (language_contract::utf8 (u8"\U0001F3A7 \u66F2")) == language_contract::utf8 (u8"\u25A1 \u66F2"));
    KIRIN_LANGUAGE_REQUIRE (! requiresJapaneseGlyphs (text_style::shownText (language_contract::utf8 (u8"\U0001F3A7"), text_style::LabelPolicy::fixed)));
    // 日本語の無い Label・TextButton でも表示のコピー（「□」）を描く（元の「🎧 Mix」を JUCE の標準描画に渡さない）。
    {
        hypha::TextLookAndFeel lookAndFeel;
        const auto pixels = [] (juce::Component& component)
        {
            component.setBounds (0, 0, 160, 24);
            juce::Image image (juce::Image::ARGB, 160, 24, true);
            juce::Graphics g (image);
            component.paintEntireComponent (g, true);
            std::vector<juce::uint32> result;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x) result.push_back (image.getPixelAt (x, y).getARGB());
            return result;
        };
        const auto label = [&] (const juce::String& text)
        {
            juce::Label component; component.setLookAndFeel (&lookAndFeel);
            component.setText (text, juce::dontSendNotification);
            const auto result = pixels (component); component.setLookAndFeel (nullptr); return result;
        };
        const auto button = [&] (const juce::String& text)
        {
            juce::TextButton component (text); component.setLookAndFeel (&lookAndFeel);
            const auto result = pixels (component); component.setLookAndFeel (nullptr); return result;
        };
        KIRIN_LANGUAGE_REQUIRE (label (language_contract::utf8 (u8"A\U0001F3A7B")) == label (language_contract::utf8 (u8"A\u25A1B")));
        KIRIN_LANGUAGE_REQUIRE (label (language_contract::utf8 (u8"A\U0001F3A7B")) != label ("AB"));
        KIRIN_LANGUAGE_REQUIRE (button (language_contract::utf8 (u8"A\U0001F3A7B")) == button (language_contract::utf8 (u8"A\u25A1B")));
        KIRIN_LANGUAGE_REQUIRE (button (language_contract::utf8 (u8"A\U0001F3A7B")) != button ("AB"));
    }
    verifyJapaneseWording();
    verifyJapaneseTerms();
    verifyJapanesePhrases();
    verifyAbsoluteAnalysisHelp();
    language_contract::verifyLookup();
    verifyJapaneseSentences();
    verifyAnalysisSlotOwners();
    language_contract::verifyCatalog();
    language_contract::verifyWidths();
    language_contract::verifyPreference();
    language_contract::verifyDrawing();
    language_contract::verifyLineBreaking();
    language_contract::verifyLookAndFeel();
}
}
