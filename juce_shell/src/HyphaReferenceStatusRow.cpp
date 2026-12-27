#include "HyphaDisplayNumber.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceBalance.h"

#include "HyphaReferenceStatusModel.h"
#include "HyphaReferenceStallNotice.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceEmptySetNotice.h"
#include "HyphaReferenceGainText.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <cmath>

// REF の状態の行（聴ける／準備中／できない）。2026-10-04 から、足元の段があるときはどの画面でも足元の左に出す
// （StatusStrip、エディターが置く）。足元の段が無い 100%・125% は REF の中の一番下。描き方はどちらも同じ。
namespace hypha::reference_ui
{
namespace
{
// 釦が自分の行に下りる時の行：18 だと日本語の字が釦の上下いっぱいになり、上の文にも付いて見えた（Logic 200%）。
// 音量の承認の釦の行は今の 18 のまま（150% の C の図の 96px を守る）。
int actionLineHeight (const State& state, const juce::TextButton& action)
{
    return state.action.kind == ActionKind::openReference && action.getButtonText() == "OPEN REFERENCE" ? 22 : 18;
}
// 状態の文は日英の空白付き区切りごとに、入るところまで出す（途中で「…」にしない）。区切りは大事な順に並んでいる
// （HyphaReferenceStatusModel.cpp）。最初の区切りも入らなければ省略記号（drawEllipsized）。2026-10-05、
// 300% で「BはAに追従中（直近10…」「…/ Aを下…」と、言いかけで切れていた。括弧の中の「/」は区切りではない
// （2026-11-12、「音量をAに合わせ中（5 / 25秒）」が「（5」で切れていた）。
juce::String fittedSegments (const juce::String& shown, const juce::Font& font, float width)
{
    if (text_style::shownWidth (font, shown) <= width) return shown;
    juce::String fitted;
    int depth = 0;
    for (int slash = 1; slash + 1 < shown.length(); ++slash)
    {
        const auto previous = shown[slash - 1];
        if (previous == '(' || previous == 0xff08) ++depth;
        if ((previous == ')' || previous == 0xff09) && depth > 0) --depth;
        if (depth > 0 || (shown[slash] != '/' && shown[slash] != 0xff0f)
            || shown[slash - 1] != ' ' || shown[slash + 1] != ' ') continue;
        const auto prefix = shown.substring (0, slash).trimEnd();
        if (prefix.isEmpty()) continue;
        if (text_style::shownWidth (font, prefix) > width) break;
        fitted = prefix;
    }
    return fitted.isNotEmpty() ? fitted : shown;
}
// A navigation action is sized for its displayed label, not a fixed approval share.
bool opensReference (const State& state, const juce::String& label)
{
    return state.action.kind == ActionKind::openReference && label == "OPEN REFERENCE";
}
bool middleBReferenceStatus (const presentation::Context& context, const State& state,
                             const juce::TextButton& action)
{
    return context.logicalWidth == 600 && state.separateComparisons && state.comparisonSlot == 3
        && action.isVisible() && opensReference (state, action.getButtonText());
}
bool separateOpenReferenceRow (const presentation::Context& context, const State& state,
                               const juce::TextButton& action, int width)
{
    if (state.action.kind == ActionKind::approveBlindLowerA && action.isVisible() && ! state.blindLargeScreen)
        return true;
    if (middleBReferenceStatus (context, state, action)) return true;
    if (context.logicalWidth > 300 || context.referenceCheck || ! action.isVisible()
        || ! opensReference (state, action.getButtonText())) return false;
    const auto font = labelFont (context, typography::TextRole::action, typography::Composition::information);
    return text_style::shownWidth (font, action.getButtonText()) + 24.0f > width / 2.0f;
}
int statusActionWidth (presentation::Context context, const juce::TextButton& action,
                       int width, bool detailed, bool fullWidth)
{
    const auto font = minimumLabelFont (labelFont (context, typography::TextRole::action,
                                                   typography::Composition::information), 14.f);
    const int minimum = detailed ? 188 : 116;
    const int limit = fullWidth ? width : juce::jmax (minimum, width / 2);
    const int pixels = juce::roundToInt (std::ceil (text_style::shownWidth (font, action.getButtonText()))) + 24;
    return juce::jmin (width, juce::jlimit (minimum, juce::jmax (minimum, limit), pixels));
}

juce::String oneLineCApproval (const State& state, const juce::String& original)
{
    if (state.action.kind != ActionKind::lowerAAndPlay
        || (! original.startsWith ("C raised to its ") && ! original.startsWith ("C lowered to its ")
            && ! original.startsWith ("C set to its "))) return {};
    const auto gain = gainText (state.appliedGainDb), below = hypha::display_number::fixedAscii (display_decimal::rounded (state.peakShortfallDb, 1), 1);
    return i18n::tr ("C level at its %1 dB limit (%2 dB below A)").replace ("%1", gain).replace ("%2", below);
}

}

bool Component::wantsReferenceStatusInPanel() const noexcept
{
    return middleBReferenceStatus (presentationContext, current, actionButton)
        || (actionButton.isVisible() && current.action.kind == ActionKind::approveBlindLowerA && ! current.blindLargeScreen);
}

// 足元の段に入らない状態の行は REF の中（横いっぱい）に出す：理由と次の一手を途中で切らない。下げた量がある間は
// 足元と REF で文が変わるので、置き場所は動かさない。
bool Component::footerWouldCutStatus (juce::Rectangle<int> footer) const
{
    if (statusRowConcealed() || ! statusLineShown()) return false;
    if (rolePreparationSpeaks (current)) return true;
    return current.heldAttenuationDb >= -0.05 && statusTextLayout (footer.withZeroOrigin()).cut;
}

int Component::statusRowHeight() const noexcept
{
    const int actionLine = actionLineHeight (current, actionButton);
    if (separateOpenReferenceRow (presentationContext, current, actionButton, panelArea().getWidth())) return 18 + actionLine;
    if (chartFirstB()) return presentationContext.logicalWidth >= 900 ? 24 : 21;
    if (! presentationContext.referenceCheck || ! actionButton.isVisible())
        return detailedLayout() ? 24 : 18;
    if (presentationContext.referenceCompact) return 18 + actionLine;
    const auto original = referenceStatusLine (current, false).text;
    const auto approval = oneLineCApproval (current, original);
    // At 125%, full limit and shortfall retain two full-width lines.
    // The approval is a distinct third line, not a narrower text column.
    if (presentationContext.density == observatory::Density::focused && approval.isNotEmpty()) return 36 + actionLine;
    if (! shortPanel() && ! detailedLayout() && approval.isEmpty()) return 18 + actionLine;
    const auto font = minimumLabelFont (labelFont (presentationContext, typography::TextRole::readout, typography::Composition::information), 14.0f);
    const auto width = panelArea().getWidth();
    const auto actionWidth = statusActionWidth (presentationContext, actionButton, width, detailedLayout(),
        shortPanel() || opensReference (current, actionButton.getButtonText()));
    const auto oneLine = detailedLayout() ? approval : juce::String();
    if (oneLine.isNotEmpty() && text_style::shownWidth (font, oneLine) <= width - actionWidth - 22) return 24;
    const auto line = text_style::shownText (original);
    if (detailedLayout() && text_style::shownWidth (font, line) <= width - actionWidth - 22) return 24;
    const auto japaneseSplit = line.indexOfChar (juce::juce_wchar (0x3002));
    const auto englishSplit = line.indexOf (". ");
    const auto split = japaneseSplit >= 0 ? japaneseSplit : englishSplit;
    if (split < 0) return (text_style::shownWidth (font, line) <= width - 16 ? 18 : 36) + actionLine;
    return text_style::shownWidth (font, line.substring (0, split + 1)) <= width - 16
        && text_style::shownWidth (font, line.substring (split + 1).trimStart())
            <= width - actionWidth - (shortPanel() ? 5 : 19) ? 18 + actionLine : 36 + actionLine;
}

// 300% の B・C・V のページの並びかどうかは、ここだけで決める（inspection の密度）。2026-10-06：200% にも当たり、200% の
// B に 300% の欄が詰まって B SET が切れ、C・V の見出しが消えていた。
bool Component::rolePage() const noexcept
{
    return current.blindLargeScreen && presentationContext.density == observatory::Density::inspection && current.separateComparisons
        && ! isBlindSession (current.blindPhase);
}


bool Component::statusRowConcealed() const noexcept
{
    // 始めた VERSION BLIND は、開示の後も終了まで PRE/POST Blind と同じ画面が窓全体を覆い、結果もそこで言う（2026-10-04）。
    return isBlindSession (current.blindPhase);
}

bool Component::statusRowHasControls() const noexcept
{
    return actionButton.isVisible() || (blindButton.isVisible() && blindButton.getParentComponent() == &statusStrip);
}

// 案内が次の一手を言っているあいだは行を出さない。断り・アクション・待ちの超過のときは出す。
bool Component::statusLineShown() const noexcept
{
    return (current.comparisonSlot == 2 && checkChangeNotice.shows (current.checkId, checkChangeClock()))
        || (current.comparisonSlot == 2 && current.song.chosen && ! songSupported (current))
        || (current.comparisonSlot == 3 && current.targetsEnabled && (current.targets.measuring || current.targets.issue.isNotEmpty()))
        || emptySongSetShown (current) || ! guideShown || current.readiness == Readiness::rejected
        || actionButton.isVisible() || current.preparationOverdue.isNotEmpty();
}

void Component::layoutStatusRow (juce::Rectangle<int> row)
{
    if (blindButton.isVisible() && blindButton.getParentComponent() == &statusStrip)
    {
        blindButton.setBounds (row.removeFromRight (detailedLayout() ? 112 : 84));
        row.removeFromRight (detailedLayout() ? 8 : 6);
    }
    if (actionButton.isVisible())
    {
        if ((presentationContext.referenceCheck && statusRowHeight() > 24)
            || separateOpenReferenceRow (presentationContext, current, actionButton, panelArea().getWidth()))
            row = row.removeFromBottom (actionLineHeight (current, actionButton))
                      .withTrimmedTop (actionLineHeight (current, actionButton) - 18 > 0 ? 2 : 0);
        // 承認のボタンは文字の幅に合わせる（量と鳴らす役まで言う。2026-10-05、300% で「Aを0.8 dB下げて
        // Bを…」と切れた。英語の「LOWER A 0.8 DB & PLAY B」も 188 に入らなかった）。最小は今までの幅、最大は行の半分。
        const bool fullWidth = current.action.kind == ActionKind::approveBlindLowerA
                            || (presentationContext.referenceCheck && shortPanel())
                            || opensReference (current, actionButton.getButtonText());
        actionButton.setBounds (row.removeFromRight (statusActionWidth (
            presentationContext, actionButton, row.getWidth(), detailedLayout(), fullWidth)));
    }
}

Component::StatusTextLayout Component::statusTextLayout (juce::Rectangle<int> statusArea) const
{
    StatusTextLayout layout;
    auto line = referenceStatusLine (current, statusInFooter() && current.heldAttenuationDb < -0.05);
    if (presentationContext.referenceCheck && detailedLayout() && actionButton.isVisible() && statusRowHeight() == 24)
        if (auto summary = oneLineCApproval (current, line.text); summary.isNotEmpty())
            line.text = std::move (summary);
    if (current.comparisonSlot == 2 && ! statusRowConcealed()
        && checkChangeNotice.shows (current.checkId, checkChangeClock()))
    {
        const auto notice = checkChangeNotice.text();
        const bool ordinary = line.kind == StatusKind::ready && current.heldAttenuationDb >= -0.05
            && current.peakShortfallDb <= 0.05 && std::abs (current.rangeShortfallDb) <= 0.5
            && current.action.kind == ActionKind::none && current.publicationIssue.isEmpty()
            && current.preparationOverdue.isEmpty() && ! current.kirinOsRequest && ! current.pendingAudition.waiting()
            && current.status != "LOW DISK SPACE / REFERENCE AVAILABLE"
            && current.status != "TEMPORARY STORAGE UNAVAILABLE / REFERENCE AVAILABLE";
        if (ordinary)
            line.text = current.bSelected ? notice + "  /  " + line.text : notice;
        else if (line.text.isNotEmpty()) line.text += "  /  " + notice;
        else line.text = notice;
    }
    if (current.comparisonSlot == 3 && current.targetsEnabled && ! isBlindSession (current.blindPhase)
        && (current.targets.measuring || current.targets.issue.isNotEmpty()))
    {
        auto notice = current.targets.measuring ? "MEASURING " + juce::String (juce::roundToInt (current.targets.progress * 100)) + "%"
                                               : current.targets.issue;
        const bool idle = ! current.bSelected && current.heldAttenuationDb >= -0.05
            && current.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::none
            && current.action.kind == ActionKind::none && ! current.kirinOsRequest;
        const bool comparisonActionFirst = !idle && (line.kind != StatusKind::ready
            || current.heldAttenuationDb < -0.05 || current.action.kind != ActionKind::none
            || current.pendingAudition.stage != reference_audition::PendingAuditionView::Stage::none
            || current.kirinOsRequest);
        if (! current.targets.measuring)
        {
            const auto* retry = notice == "FILE UNREADABLE" || notice == "AUDIO INVALID" || notice == "MEASUREMENT UNAVAILABLE" ? "Try another WAV or AIFF"
                : notice == "MEASUREMENT DID NOT START" ? "Add it again"
                : notice == "A SPAN UNAVAILABLE" ? (targetBar.isExpanded() ? "Play A, then retry MAKE TARGET"
                                                                             : "Play A, then DETAILS and MAKE TARGET")
                : notice == "FILE TOO SHORT" ? "Choose a longer audio file"
                : notice == "SAMPLE RATE" ? "Try a 48 kHz audio file"
                : notice == "FILE CHANGED" ? "Wait for the file to finish updating, then add it again"
                : notice == "MONO / STEREO" ? "Choose a mono or stereo file" : nullptr;
            if (notice == "SAMPLE RATE" && ! comparisonActionFirst && aSpectrumReady (current))
                notice = "A is shown. Add a 48 kHz file";
            else if (retry && !comparisonActionFirst) notice += " / " + juce::String (retry);
            // Keep the queue count, but give the comparison the only recovery action.
            if (comparisonActionFirst && current.targets.showingQueue)
                notice = juce::String (current.targets.waiting) + " QUEUED";
        }
        if (idle) line = { current.targets.measuring || current.targets.showingQueue ? StatusKind::waiting : StatusKind::unable, notice };
        // A temporary failure must survive fitting while the audition and its controls stay active.
        else if (! current.targets.measuring && ! current.targets.showingQueue)
        {
            line.text = notice + " / " + line.text;
            line.startsWithBPositionWait = false;
        }
        else line.text += " / " + notice;
    }
    if (presentationContext.referenceCompact && current.comparisonSlot == 2
        && (line.text.startsWith ("C raised to its ") || line.text.startsWith ("C lowered to its ")
            || line.text.startsWith ("C set to its ")) && current.peakShortfallDb > 0.05)
        line.text = "C LIMIT " + gainText (current.appliedGainDb) + " dB / "
                  + hypha::display_number::fixedAscii (current.peakShortfallDb, 1) + " dB BELOW A";
    // In the smallest B view the playback mode belongs in DETAILS. Keep warnings and
    // attenuation intact; only shorten the ordinary playing description.
    if (presentationContext.referenceCompact && current.comparisonSlot == 3 && ! targetBar.isExpanded()
        && current.bSelected && current.audibleComparisonSlot == 3 && current.audibleHeard
        && line.kind == StatusKind::ready && current.action.kind == ActionKind::none
        && current.heldAttenuationDb >= -0.05 && current.peakShortfallDb <= 0.05
        && std::abs (current.rangeShortfallDb) <= 0.5 && current.publicationIssue.isEmpty()
        && current.targets.issue.isEmpty() && ! current.targets.measuring && current.preparationOverdue.isEmpty()
        && current.status != "LOW DISK SPACE / REFERENCE AVAILABLE"
        && current.status != "TEMPORARY STORAGE UNAVAILABLE / REFERENCE AVAILABLE")
        line.text = "B PLAYING";
    const auto emptySet = emptySongSetNotice (current);
    if (emptySet.isNotEmpty() && ! statusRowConcealed())
    {
        // Keep any shortfall, attenuation, failure, or required action first.
        const bool ordinary = (line.kind == StatusKind::ready
                               || (! current.bSelected && line.kind == StatusKind::waiting))
            && current.heldAttenuationDb >= -0.05 && current.peakShortfallDb <= 0.05
            && std::abs (current.rangeShortfallDb) <= 0.5 && current.publicationIssue.isEmpty()
            && current.targets.issue.isEmpty() && ! current.targets.measuring && current.preparationOverdue.isEmpty()
            && current.action.kind == ActionKind::none && ! current.kirinOsRequest
            && ! current.pendingAudition.waiting()
            && current.status != "LOW DISK SPACE / REFERENCE AVAILABLE"
            && current.status != "TEMPORARY STORAGE UNAVAILABLE / REFERENCE AVAILABLE";
        line.text = ordinary ? emptySet : line.text + " / " + emptySet;
    }
    layout.line = line;
    auto available = statusArea;  // REF の中では 1・2・REVEAL を置いた残り（レイアウトが入れ物の大きさで決める）
    // 承認・VERSION BLIND のボタンの手前まで（ボタンの幅は文字に合わせて決まる、layoutStatusRow）。
    if (blindButton.isVisible() && blindButton.getParentComponent() == &statusStrip)
        available.setRight (juce::jmin (available.getRight(), blindButton.getX() - 8));
    if (actionButton.isVisible() && actionButton.getParentComponent() == &statusStrip)
    {
        if (separateOpenReferenceRow (presentationContext, current, actionButton, panelArea().getWidth()))
            available = available.withHeight (18);
        else available.setRight (juce::jmin (available.getRight(), actionButton.getX() - 6));
    }
    // 鳴っている役の gain の読みは要るだけの幅（右）。残りを状態の文に渡す（C は MATCH の横に出す）。案内が出ている
    // あいだと Blind の間は出さない（Blind では gain がどちらが鳴っているかの手がかりになる）。
    const bool gainShown = detailedLayout() && current.bSelected && current.audibleHeard && std::isfinite (current.appliedGainDb) && current.comparisonSlot != 2
                        && ! guideShown && ! isBlindSession (current.blindPhase)
                        && ! (current.comparisonSlot == 3 && current.audibleComparisonSlot == 3 && actionButton.isVisible()
                              && current.action.kind == ActionKind::lowerAAndPlay);
    const auto gainFont = labelFont (presentationContext, typography::TextRole::status, typography::Composition::information);
    layout.gain = gainShown ? gainReadout (current) : juce::String();
    if (gainShown && chartFirstB() && current.audibleComparisonSlot == 3 && ! current.gainLimited && ! current.originalAudition)
        layout.gain = "MATCH " + gainText (displayGainDb (current, current.appliedGainDb)) + " dB";
    layout.primary = available;
    layout.gainArea = gainShown ? layout.primary.removeFromRight (juce::jmin (available.getWidth() / 2,
                                      juce::roundToInt (std::ceil (text_style::shownWidth (gainFont, layout.gain))) + 12))
                                : juce::Rectangle<int>();
    layout.textArea = layout.primary.reduced (4, 0).withTrimmedLeft (12);
    const auto font = minimumLabelFont (labelFont (presentationContext, typography::TextRole::readout, typography::Composition::information), 14.0f);
    auto shown = text_style::shownText (line.text);
    const auto width = static_cast<float> (layout.textArea.getWidth());
    if (i18n::current() == i18n::Language::japanese && current.comparisonSlot == 2 && !actionButton.isVisible()
        && line.text.endsWith (" / PRESS C"))
    {
        const auto shortAction = i18n::tr ("PRESS C");
        if (shown.endsWith (shortAction))
        {
            const auto polite = shown.dropLastCharacters (shortAction.length()) + juce::String::fromUTF8 (u8"Cを押します");
            if (text_style::shownWidth (font, polite) <= width) shown = polite;
        }
    }
    layout.text = fittedSegments (shown, font, width);
    // If the full B position wait won't fit, keep its complete reason rather
    // than trying to squeeze in part of the instruction. The hover keeps both.
    if (current.comparisonSlot == 3 && line.kind == StatusKind::waiting && layout.text == shown
        && line.startsWithBPositionWait
        && text_style::shownWidth (font, shown) > width)
    {
        auto stop = shown.indexOfChar (juce::juce_wchar (0x3002)); // Japanese full stop
        if (stop < 0) stop = shown.indexOf ("; ");
        if (stop > 0) layout.text = shown.substring (0, stop);
    }
    layout.cut = layout.text != shown || text_style::shownWidth (font, layout.text) > width;
    return layout;
}

// 状態の文が切れているときの全文（どの大きさでも指すと読める：300% は足元の段の全幅、ほかは吹き出し）。
juce::String Component::statusLineWhole() const
{
    if (statusRowConcealed() || ! statusLineShown() || ! statusStrip.isVisible()) return {};
    const auto layout = statusTextLayout (statusStrip.getLocalBounds());
    const auto full = referenceStatusLine (current, statusInFooter() && current.heldAttenuationDb < -0.05).text;
    if (presentationContext.referenceCompact && current.comparisonSlot == 2
        && layout.line.text.startsWith ("C LIMIT ") && full != layout.line.text) return full;
    if (presentationContext.referenceCheck && detailedLayout() && oneLineCApproval (current, full).isNotEmpty()
        && full != layout.line.text) return full;
    return layout.cut ? layout.line.text : juce::String {};
}

// 足元で状態の文が切れているときは、文を指すと全文を足元の段の全幅に出す（PluginEditorHelpLine.cpp）。
juce::String Component::statusLineHelp (juce::Point<int> stripPoint) const
{
    const auto whole = statusLineWhole();
    return whole.isNotEmpty() && statusTextLayout (statusStrip.getLocalBounds()).primary.contains (stripPoint) ? whole
                                                                                                           : juce::String {};
}

void Component::paintStatusRow (juce::Graphics& g, juce::Rectangle<int> statusArea) const
{
    if (statusRowConcealed()) return;
    const auto layout = statusTextLayout (statusArea);
    const auto kind = layout.line.kind;
    const auto statusColour = kind == StatusKind::ready ? COL_SPECTRUM_DELTA_BR : kind == StatusKind::waiting ? COL_FLORA_BR : COL_TEXT_SECONDARY;
    if (statusLineShown())
    {
        paintStatusDot (g, presentationContext.referenceCheck && actionButton.isVisible() && statusRowHeight() > 24
                          ? layout.primary.withHeight (18) : layout.primary, kind);
        // B の曲のファイルが見つからない行は、C の下の行と同じ明るさで読ませる。
        const bool missingB = current.comparisonSlot == 3 && preparationFailed (current.rolePreparation);
        g.setColour (presentationContext.referenceCheck || presentationContext.referenceCompact || missingB ? COL_NORMAL : statusColour.withAlpha (0.92f));
        g.setFont (minimumLabelFont (labelFont (presentationContext, typography::TextRole::readout, typography::Composition::information), 14.0f));
        const auto full = text_style::shownText (layout.line.text);
        const auto split = full.indexOfChar (juce::juce_wchar (0x3002));
        const auto englishSplit = full.indexOf (". ");
        if ((presentationContext.referenceCompact && presentationContext.referenceCheck && actionButton.isVisible())
            || separateOpenReferenceRow (presentationContext, current, actionButton, panelArea().getWidth()))
        {
            // 入り切らない時は文の切れ目（「 / 」の前の理由）で止める。次の一手は下のボタンが持つ。
            const auto row = statusArea.removeFromTop (18).withTrimmedLeft (16);
            text_style::drawEllipsized (g, fittedSegments (full, g.getCurrentFont(), static_cast<float> (row.getWidth())),
                                        row, juce::Justification::centredLeft);
        }
        else if (presentationContext.referenceCheck && actionButton.isVisible() && statusRowHeight() > 24 && (split >= 0 || englishSplit >= 0))
        {
            const auto end = split >= 0 ? split + 1 : englishSplit + 1;
            auto first = statusArea.removeFromTop (18).withTrimmedLeft (16);
            auto second = statusArea.removeFromTop (18).withTrimmedLeft (shortPanel() ? 2 : 16);
            if (statusRowHeight() < 50) second.setRight (actionButton.getX() - 3);
            text_style::drawEllipsized (g, full.substring (0, end), first, juce::Justification::centredLeft);
            text_style::drawEllipsized (g, full.substring (end).trimStart(), second, juce::Justification::centredLeft);
        }
        else if (presentationContext.referenceCheck && actionButton.isVisible() && statusRowHeight() > 24)
        {
            auto textArea = statusArea.withTrimmedBottom (actionLineHeight (current, actionButton)).withTrimmedLeft (16);
            text_style::drawLines (g, full, textArea, juce::Justification::centredLeft, textArea.getHeight() / 18);
        }
        else
        {
            auto footerText = layout.text;
            if (chartFirstB() && current.audibleComparisonSlot == 3 && kind == StatusKind::ready)
            {
                auto parts = juce::StringArray::fromTokens (layout.line.text.replace ("  /  ", "\n"), "\n", "");
                const auto playing = playingSection (current);
                const bool headerSpeaks = ! chartFirstAudibleB (current).isEmpty();
                const auto offered = "B FOLLOWS A" + (std::abs (current.audibleFollowOffsetSeconds) < 0.005
                                                      ? juce::String() : " " + followOffsetText (current.audibleFollowOffsetSeconds));
                for (int i = parts.size(); --i >= 0;)
                {
                    if (headerSpeaks && (parts[i] == playing || (current.followA && parts[i] == offered)))
                        parts.remove (i);
                    else
                    {
                        const auto part = parts[i].startsWith ("B ") ? parts[i].substring (2) : parts[i];
                        const auto unit = part.indexOf (" dB ");
                        const auto relation = unit < 0 ? juce::String {} : part.substring (unit + 4);
                        if (relation.startsWith ("UNDER A") || relation.startsWith ("OVER A"))
                        {
                            if (i18n::current() == i18n::Language::english) parts.set (i, "LEVEL " + part);
                            else
                            {
                                const auto limit = relation.endsWith ("(LEVEL MATCH LIMIT)") ? u8"（調整上限）"
                                    : relation.endsWith ("(FOLLOW LIMIT)") ? u8"（追従上限）"
                                    : relation.endsWith ("(PEAK LIMIT)") ? u8"（Peak上限）" : u8"";
                                parts.set (i, juce::String::fromUTF8 (u8"音量がAより") + part.substring (0, unit) + " dB"
                                    + juce::String::fromUTF8 (relation.startsWith ("UNDER A") ? u8"小さい" : u8"大きい")
                                    + juce::String::fromUTF8 (limit));
                            }
                        }
                    }
                }
                const auto width = static_cast<float> (layout.textArea.getWidth());
                const auto font = g.getCurrentFont();
                const auto fit = [&]
                {
                    return fittedSegments (text_style::shownText (parts.joinIntoString ("  /  ")), font, width);
                };
                const auto showsIssue = [&] (const juce::String& issue)
                {
                    return footerText.contains (issue) && text_style::shownWidth (font, footerText) <= width;
                };
                footerText = fit();
                // The peak action owns its place. If the full publication failure does not fit beside it,
                // keep the failure visible in brief without changing the full status shown on hover.
                if (current.comparisonSlot == 3 && current.action.kind == ActionKind::lowerAAndPlay
                    && current.peakShortfallDb > 0.05
                    && current.publicationIssue == "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS"
                    && ! showsIssue (text_style::shownText (current.publicationIssue)))
                    if (const auto issue = parts.indexOf (current.publicationIssue); issue >= 0)
                    {
                        const auto shortIssue = text_style::shownText ("B UPDATE FAILED");
                        parts.set (issue, shortIssue);
                        footerText = fit();
                        if (! showsIssue (shortIssue))
                        {
                            // Keep the same level, direction and unit as the full peak-approval model.
                            const auto shortfall = juce::jmax (current.peakShortfallDb, current.rangeShortfallDb);
                            const auto amount = hypha::display_number::fixedAscii (shortfall, 1);
                            const auto direct = i18n::tr (juce::String::fromUTF8 (u8"B update failed · level %1 dB below A")
                                .replace ("%1", amount));
                            footerText = i18n::current() == i18n::Language::japanese && text_style::shownWidth (font, direct) > width
                                ? shortIssue + juce::String::fromUTF8 (u8"・音量 A") + gainText (-shortfall) + " dB"
                                : direct;
                        }
                    }
            }
            text_style::drawEllipsized (g, footerText, layout.textArea, juce::Justification::centredLeft);
        }
    }
    if (layout.gain.isNotEmpty())
    {
        const auto gainColour = current.gainLimited ? COL_FLORA_BR : chartFirstB() ? COL_NORMAL : COL_MUTED;
        g.setColour (chartFirstB() ? gainColour : gainColour.withAlpha (0.9f));
        g.setFont (labelFont (presentationContext, typography::TextRole::status, typography::Composition::information));
        text_style::drawEllipsized (g, layout.gain, layout.gainArea.reduced (4, 0), juce::Justification::centredRight);
    }
}
}
