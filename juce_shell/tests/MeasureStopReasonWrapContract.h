#pragma once
#include "../src/HyphaStopReasonWrap.h"
#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaBalancedReason.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryContract.h"

namespace hypha::tests::measure_stop_reason
{
inline bool verifyCachedReasonGeometry (const juce::Font& font)
{
    using text_style::LabelPolicy;
    using namespace text_style::stop_reason;
    using text_style::PaintMemo;
    using measure_face::ReasonPlacement;
    PaintMemo<std::tuple<juce::String, juce::Font, int>, ReasonPlacement, 8> cached;
    const auto en = juce::String ("Keep playback stopped while you wait for Start.\nConfirm the current device size.");
    const auto ja = juce::String::fromUTF8 (u8"開始が有効になるまで待機\n装置の設定は確認済み");
    for (const auto& text : { en, ja })
    for (const int width : { 180, 300, 600, 900 })
    for (const auto height : { 10.0f, 13.25f })
    {
        const auto current = labelFont (font, height);
        const auto paragraphs = juce::StringArray::fromLines (text);
        if (paragraphs.size() != 2 || paragraphs[0].isEmpty() || paragraphs[1].isEmpty()) return false;
        const auto heightAt = [&] (const juce::String& p, int w)
        {
            return text_style::shownWrappedHeight (p, current, juce::jmax (1, w), LabelPolicy::fixed);
        };
        float sum = 0.0f;
        for (const auto& p : paragraphs) sum += heightAt (p, width);
        const auto gap = juce::jmax (0.0f, (heightAt (paragraphs.joinIntoString ("\n"), width) - sum)
                                             / float (paragraphs.size() - 1));
        int count = 0;
        const auto calculate = [&] { return measure_face::measureReasonPlacement (paragraphs, width,
            [&] (const juce::String& p, int w) { ++count; return heightAt (p, w); }); };
        const auto first = cached.get ({ text, current, width }, true, calculate);
        const auto calls = count;
        const auto repeat = cached.get ({ text, current, width }, true, calculate);
        if (calls == 0 || count != calls || ! std::isfinite (gap)
            || first.paragraphs.size() != 2 || repeat.paragraphs.size() != 2
            || first.gap != gap || repeat.gap != gap) return false;
        std::size_t i = 0;
        float oldY = 11.0f, newY = oldY;
        for (const auto& p : paragraphs)
        {
            const auto full = heightAt (p, width);
            auto oldWidth = width;
            for (auto w = width - 2; w >= width * 3 / 5 && heightAt (p, w) <= full; w -= 2) oldWidth = w;
            const auto& a = first.paragraphs[i];
            const auto& b = repeat.paragraphs[i++];
            if (a.fullHeight != full || b.fullHeight != full || a.width != oldWidth || b.width != oldWidth
                || juce::roundToInt (oldY) != juce::roundToInt (newY)
                || paragraph (p, current, oldWidth, width).lines != computeParagraph (p, current, a.width, width).lines)
                return false;
            oldY += full + gap;
            newY += a.fullHeight + first.gap;
        }
        // At wide width both paragraphs fit a row: compare the actual renderer's
        // second row start with the previous independent placement calculation.
        if (width == 900)
        {
            juce::Image image (juce::Image::RGB, width, 160, true);
            juce::Graphics graphics (image);
            graphics.setFont (labelFont (current, current.getHeight()));
            text_style::ShownTextLog observed;
            measure_face::drawBalancedReason (graphics, text, { 0, 11, width, 142 });
            if (observed.areas().size() != 2u || observed.areas()[0].getY() != 11.0f
                || observed.areas()[1].getY() != float (juce::roundToInt (11.0f + heightAt (paragraphs[0], width) + gap)))
                return false;
        }
    }
    return true;
}

// The Pro Tools stopped-audio instruction is drawn whole at the two large editor sizes.
inline bool verifyProToolsStoppedFit()
{
    using namespace measure_face;
    const auto clean = [] (const juce::String& s) { return s.removeCharacters (" \t\r\n"); };
    for (const auto size : { std::pair { 900, 600 }, std::pair { 1200, 800 } })
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (const int rows : { 0, 6 })
    {
        const i18n::ScopedLanguage scope (language);
        const auto shell = observatory::shellLayout (observatory::Role::post,
            { size.first, size.second }, observatory::GuidePresence::absent);
        const juce::Rectangle<int> body { shell.body.x, shell.body.y, shell.body.width, shell.body.height };
        MeasurePresentation view;
        view.pathState = i18n::tr ("DAW: STOPPED");
        view.disabledReason = i18n::tr (MeasureLayout::blockText ("BLOCKED AAX NO RECENT PROCESSING"));
        for (int i = 0; i < rows; ++i)
            view.automatic.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
        juce::Image image (juce::Image::RGB, size.first, size.second, true);
        juce::Graphics g (image);
        text_style::ShownTextLog log;
        const KirinMeasureSoundView sound {};
        paint (g, body, false, false, presentation::forEditor (size.first, size.second), {}, sound, {},
               nullptr, KIRIN_MEASURE_AB_UNAVAILABLE, false, false, false, {}, &view);
        if (! clean (log.texts().joinIntoString ({})).contains (clean (text_style::shownText (view.disabledReason))))
            return false;
    }
    return true;
}

inline bool verify()
{
    using namespace text_style::stop_reason;
    if (! verifyProToolsStoppedFit()) return false;
    const auto font = labelFont (presentation::defaultContext(), typography::TextRole::status);
    if (! verifyCachedReasonGeometry (font)) return false;
    const auto jp = juce::String::fromUTF8 (u8"開始が有効になるまで待機");
    const int compact = juce::roundToInt (std::ceil (text_style::shownWidth (
        font, juce::String::fromUTF8 (u8"開始が有効になるまで"), text_style::LabelPolicy::fixed))) + 1;
    const auto a = paragraph (jp, font, compact, compact);
    const auto sameText = [] (const Plan& p, const juce::String& full) {
        return p.before.size() >= p.lines.size()
            && p.lines.joinIntoString ({}).removeCharacters (" \t") == full.removeCharacters (" \t");
    };
    if (! a.changed() || a.before.size() != 2 || a.lines.size() != 2 || ! sameText (a, jp)
        || tailUnits (a.before[1], true) != 2 || tailUnits (a.lines[1], true) < 3
        || tailUnits (juce::String::fromUTF8 (u8"非録音を未確認"), true) != 7
        || tailUnits ("0.4-second", false) != 1) return false;

    const juce::String en = "Keep playback stopped while you wait for Start.";
    const auto min = juce::roundToInt (std::ceil (text_style::shownWidth (
        font, "Keep playback stopped while you wait for", text_style::LabelPolicy::fixed))) + 1;
    bool found = false;
    for (int width = min - 28; width <= min + 100; ++width)
    {
        const auto p = paragraph (en, font, width, width);
        if (p.changed() && tailUnits (p.before[p.before.size() - 1], false) == 1
            && tailUnits (p.lines[p.lines.size() - 1], false) >= 2 && sameText (p, en))
            found = true;
    }
    if (! found || paragraph ("Ready", font, 200, 200).changed()
        || paragraph (juce::String::fromUTF8 (u8"待機"), font, 200, 200).changed()
        || naturalBoundary ("REAPER", 3, false)
        || naturalBoundary (juce::String::fromUTF8 (u8"計測、次"), 2, true))
        return false;

    juce::Image image (juce::Image::RGB, 300, 100, true);
    juce::Graphics g (image);
    g.setFont (labelFont (font, font.getHeight()));
    text_style::ShownTextLog observed;
    if (drawIfBalanced (g, jp, { 0, 0, compact, 3 }, compact, juce::Justification::topLeft)) return false;
    if (! drawIfBalanced (g, jp, { 0, 0, compact, 60 }, compact, juce::Justification::topLeft)) return false;
    if (observed.texts() != a.lines || observed.areas().size() != 2u
        || observed.areas()[0].getBottom() > observed.areas()[1].getY()) return false;

    const auto compactNotice = juce::String::fromUTF8 (
        u8"無音の確認中に音の入力あり\n測定専用の音源トラックのMIDI・その他の入力を停止\n開始が有効になるまで待機");
    const auto tight = tightRows (compactNotice, font, 230);
    if (tight.lines.size() < 3 || tight.height() >= completeHeight (compactNotice, font, 230)
        || tight.lines.joinIntoString ({}).removeCharacters (" \t\r\n")
            != compactNotice.removeCharacters (" \t\r\n")) return false;
    observed.clear();
    if (drawTightRows (g, tight, { 8, 5, 230, tight.height() - 1 }, juce::Justification::topLeft)
        || ! observed.texts().isEmpty()) return false;
    if (! drawTightRows (g, tight, { 8, 5, 230, tight.height() }, juce::Justification::topLeft)
        || observed.texts() != tight.lines) return false;
    for (size_t i = 1; i < observed.areas().size(); ++i)
        if (observed.areas()[i - 1].getBottom() > observed.areas()[i].getY() + 0.01f) return false;
    if (observed.areas().back().getBottom() > 5.0f + float (tight.height())) return false;
    const measure_face::MeasureLayout shortPanel ({ 0, 0, 280, 100 });
    const auto compactPanel = shortPanel.compactSelectedSignalPlan();
    if (compactPanel.header.getHeight() != 18 || compactPanel.controls.getHeight() != 22
        || compactPanel.controls.getBottom() != shortPanel.controls.getBottom()
        || compactPanel.main.getY() != compactPanel.header.getBottom()
        || compactPanel.main.getBottom() != compactPanel.controls.getY()
        || compactPanel.main.getHeight() <= shortPanel.main.getHeight()) return false;
    // Existing render target reads the live catalog at each displayed size.
    constexpr const char* reasons[] = { "BLOCKED SONAR DEVICE BUFFER", "BLOCKED CUBASE DEVICE BUFFER",
        "BLOCKED CUBASE NO RECENT PROCESSING", "BLOCKED LOGIC ROUTE", "BLOCKED AU LOGIC STOPPED CALLBACK",
        "BLOCKED REAPER DEVICE BUFFER", "BLOCKED AAX NO RECENT PROCESSING",
        "BLOCKED WIN SIGNAL FAMILY", "BLOCKED WIN SIGNAL CLOCK", "BLOCKED WIN SIGNAL BUFFER" };
    for (const int width : { 300, 600, 900 })
    {
        const auto p = presentation::forEditor (width, width * 2 / 3);
        const auto base = labelFont (labelFont (p, typography::TextRole::body), 12.0f);
        const auto jaFont = nativeTextFontLike (base);
        const measure_face::MeasureLayout frame ({ 0, 0, width - 20, width * 2 / 3 - 75 });
        const auto room = frame.compactSelectedSignalPlan().planPlot();
        for (const auto* code : reasons)
        {
            const auto key = measure_face::MeasureLayout::compactBlockText (code);
            for (const auto language : { i18n::Language::english, i18n::Language::japanese })
            {
                const auto text = i18n::translate (key, language);
                const auto chosen = language == i18n::Language::japanese ? jaFont : base;
                const auto rows = tightRows (text, chosen, room.getWidth());
                if (juce::String (code).startsWith ("BLOCKED WIN SIGNAL")
                    && ! text.endsWith (language == i18n::Language::japanese
                        ? juce::String::fromUTF8 (juce::String (code) == "BLOCKED WIN SIGNAL BUFFER"
                              ? u8"再生音はSOUNDで測定できます。" : u8"再生音の測定はSOUNDで")
                        : juce::String ("Playback: measure in SOUND."))) return false;
                const auto clean = [] (juce::String s) { return s.removeCharacters (" \t\r\n"); };
                if (text.isEmpty() || rows.lines.size() < 1 || rows.lines.size() > 2
                    || rows.height() > room.getHeight() || clean (rows.lines.joinIntoString ({})) != clean (text))
                    return false;
                for (const auto& line : rows.lines)
                    if (text_style::shownWidth (chosen, line, text_style::LabelPolicy::fixed)
                        > room.getWidth() + 0.5f) return false;
            }
        }
    }
    // Compact AUTO uses a single action row. At 300 logical pixels keep the
    // same operation in both languages without relying on an ellipsis.
    const auto compactUi = presentation::forEditor (300, 200);
    const auto autoFace = labelFont (compactUi, typography::TextRole::action);
    constexpr const char* autoReasons[] = {
        "BLOCKED PAIR", "BLOCKED STOPPED PAIR", "BLOCKED PRE UNAVAILABLE", "BLOCKED PRE NOT RUNNING",
        "BLOCKED NATIVE FORMAT CHANGED", "BLOCKED OFFLINE RENDER", "BLOCKED OUTPUT", "BLOCKED SIGNAL OUTPUT", "BLOCKED MUTES LEFT",
        "BLOCKED AU RECORDING OR BYPASS", "BLOCKED AU FORMAT", "BLOCKED AU LOGIC BUFFER",
        "BLOCKED LOGIC DUPLICATE PRE", "BLOCKED LOGIC DUPLICATE POST",
        "BLOCKED AU LOGIC STOPPED CALLBACK", "BLOCKED AAX NO RECENT PROCESSING",
        "BLOCKED REAPER NO RECENT PROCESSING", "BLOCKED STUDIO PRO DEVICE BUFFER",
        "BLOCKED SONAR DEVICE BUFFER" };
    for (const auto* code : autoReasons)
    {
        const auto key = measure_face::MeasureLayout::autoInventoryBlockText (code);
        for (const auto locale : { i18n::Language::english, i18n::Language::japanese })
        {
            const auto text = i18n::translate (key, locale);
            if (text.isEmpty() || text.containsChar ('\n')
                || text_style::shownWrappedHeight (text, autoFace, 254, text_style::LabelPolicy::fixed)
                    > 1.3f * autoFace.getHeight()) return false;
        }
    }
    // Use the existing fixed text layout, not a character-count approximation.
    constexpr const char* resultCopy[] = { "Run interrupted", "PRE to POST time: not enough readings", "Save points; no resume.",
        "Save not available.", "Measurement interrupted. Check PRE and POST before measuring again." };
    for (const int width : {300, 600, 900})
        for (const auto language : {i18n::Language::english, i18n::Language::japanese})
            for (const auto* key : resultCopy)
            {
                const auto font = labelFont (presentation::forEditor (width, width * 2 / 3),
                                             typography::TextRole::status);
                const auto text = i18n::translate (key, language);
                const auto wrapped = paragraph (text, font, width - 70, width - 70);
                if (wrapped.lines.isEmpty() || wrapped.lines.size() > 2 || ! sameText (wrapped, text))
                    return false;
                for (const auto& line : wrapped.lines)
                    if (text_style::shownWidth (font, line, text_style::LabelPolicy::fixed) > width - 69.5f) return false;
            }
    const measure_face::MeasureLayout large ({ 0, 0, 600, 400 });
    const auto regular = large.compactSelectedSignalPlan();
    return regular.header == large.header && regular.controls == large.controls && regular.main == large.main;
}
}

// N908: kept with the stop-reason contract it extends (ui_render_contract_test.cpp is at its line budget).
#include "MeasureAutoHeadingContract.h"
