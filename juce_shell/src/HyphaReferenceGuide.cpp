#include "HyphaReferenceGuide.h"

#include "HyphaReferenceComponent.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferencePendingUI.h"
#include "HyphaReferenceMetricPainter.h"
#include "HyphaReferenceStages.h"
#include "HyphaReferenceStallNotice.h"
#include "HyphaTextStyle.h"

#include <cmath>
#include <tuple>

namespace hypha::reference_ui
{
namespace
{
// A step the page itself can deliver never reads "Ready" while its button cannot: the DAW has
// stopped, or the callback has not confirmed the buffer yet.
SourceStep shownStep (SourceStep step, bool audible, bool playing) noexcept
{
    if (audible) return SourceStep::ready;
    if (step == SourceStep::ready || (! playing && step == SourceStep::aligning))
        return playing ? SourceStep::loadingAudio : SourceStep::playDaw;
    return step;
}

enum class Mark { ready, action, waiting };
constexpr float roleFloor = 19.f, stateFloor = 18.f;

// The guide marks a step that settles by itself (one with a wait limit) apart from one the person moves.
Mark markFor (SourceStep step) noexcept
{
    return step == SourceStep::ready ? Mark::ready : automaticStage (step) ? Mark::waiting : Mark::action;
}

juce::Colour markColour (Mark mark)
{
    return mark == Mark::ready ? COL_SPECTRUM_DELTA_BR : mark == Mark::action ? COL_FLORA_BR : COL_MUTED;
}

juce::Font guideFont (presentation::Context context, typography::TextRole role, float floor = 15.0f)
{
    return minimumLabelFont (labelFont (context, role, typography::Composition::information), floor);
}

int lineOf (presentation::Context context, typography::TextRole role)
{
    return juce::roundToInt (std::ceil (juce::jmax (typography::resolve (
        context, role, typography::Composition::information).lineHeight, guideFont (context, role).getHeight() + 2.f)));
}

// The height `text` takes wrapped to `width` in the font it is drawn in.
int wrappedHeight (const juce::String& text, const juce::Font& font, int width)
{
    return juce::roundToInt (std::ceil (text_style::shownWrappedHeight (text, font, width)));
}

struct Row
{
    const char* letter;
    const char* role;
    juce::String state;
    Mark mark;
};

juce::String detailForWidth (const juce::String& text, const juce::Font& font, int width)
{
    const auto shown = text_style::shownText (text);
    if (! requiresJapaneseGlyphs (shown) || text != stageOf (SourceStep::playDaw).detail) return text;
    const auto clauses = juce::StringArray::fromTokens (shown, juce::String::fromUTF8 (u8"、"), {});
    juce::String result, line;
    for (int i = 0; i < clauses.size(); ++i)
    {
        const auto clause = clauses[i] + (i + 1 < clauses.size() ? juce::String::fromUTF8 (u8"、") : juce::String());
        if (line.isNotEmpty() && text_style::shownWidth (font, line + clause) > static_cast<float> (width))
        { result += line + "\n"; line.clear(); }
        line += clause;
    }
    return result + line;
}

bool stackRow (const Row& item, presentation::Context context, int width)
{
    if (! observatory::isFullDensity (context.density)) return false;
    const auto role = juce::roundToInt (std::ceil (text_style::shownWidth (
        guideFont (context, typography::TextRole::body, roleFloor), item.role)));
    const auto state = juce::roundToInt (std::ceil (text_style::shownWidth (
        guideFont (context, typography::TextRole::body, stateFloor), item.state)));
    return role + 8 + state > width - 34;
}

// At the compact sizes a row is the letter and its step; from 200% it also says what the source is.
bool paintRow (juce::Graphics& g, juce::Rectangle<int> row, const Row& item,
               presentation::Context context)
{
    const bool described = observatory::isFullDensity (context.density);
    const bool stacked = stackRow (item, context, row.getWidth());
    using typography::TextRole;
    const auto colour = markColour (item.mark);
    const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre (
        { static_cast<float> (row.getX()) + 4.0f, static_cast<float> (row.getCentreY()) });
    g.setColour (colour);
    if (item.mark == Mark::ready) g.fillEllipse (dot);
    else g.drawEllipse (dot, 1.2f);
    row.removeFromLeft (14);
    g.setFont (minimumLabelFont (guideFont (context, TextRole::action, roleFloor), roleFloor));
    text_style::drawText (g, item.letter, row.removeFromLeft (20), juce::Justification::centredLeft);
    const auto roleFont = guideFont (context, TextRole::body, roleFloor);
    const auto stateFont = guideFont (context, TextRole::body, stateFloor);
    const auto stateWidth = juce::roundToInt (std::ceil (text_style::shownWidth (stateFont, item.state)));
    // Leave the whole reason its measured width, including longer Japanese B states.
    const auto neededRole = juce::roundToInt (std::ceil (text_style::shownWidth (roleFont, item.role))) + 8;
    const auto roleWidth = juce::jlimit (0, row.getWidth(),
        juce::jmin (juce::jmax (row.getWidth() * 11 / 20, neededRole), row.getWidth() - stateWidth));
    const auto role = stacked ? row.removeFromTop (row.getHeight() / 2)
        : described ? row.removeFromLeft (roleWidth).withTrimmedRight (8) : juce::Rectangle<int>();
    g.setColour (COL_TEXT_SECONDARY.interpolatedWith (COL_NORMAL, .52f));
    g.setFont (minimumLabelFont (roleFont, roleFloor));
    if (described)
        text_style::drawEllipsized (g, item.role, role, juce::Justification::centredLeft);
    g.setColour (item.mark == Mark::waiting ? COL_TEXT_SECONDARY.interpolatedWith (COL_NORMAL, .42f) : colour);
    g.setFont (minimumLabelFont (stateFont, stateFloor));
    text_style::drawEllipsized (g, item.state, row, juce::Justification::centredLeft);
    return (! described || text_style::shownWidth (roleFont, item.role) <= static_cast<float> (role.getWidth()))
        && stateWidth <= row.getWidth();
}
}

namespace
{
Guide stepGuide (const State& state)
{
    Guide result;
    result.playing = state.aAvailable;
    result.reference = state.referenceStep;  // B's button uses this same editor step.
    result.version = shownStep (state.versionStep, canHearVersion (state), state.aAvailable);
    result.check = shownStep (state.checkStep, canHearCheck (state), state.aAvailable);
    // B（REF）の画面は B セットの曲を出す（V・C の始め方の案内は重ねない）。
    result.shown = state.separateComparisons && state.osAccess != os_access::State::unowned && state.comparisonSlot != 3
        && ! state.bSelected && ! isBlindSession (state.blindPhase)
        && result.version != SourceStep::ready && result.check != SourceStep::ready
        && ! (state.comparisonSlot == 2 && !state.viewBindings.empty()
            && (state.detailedMeasurement || !state.profiles.empty()
                || (state.visualTimeline && (state.visualTimeline->aKirin || state.visualTimeline->aTicks))))
        // 2026-11-11：A を押しても、出ていた V の見比べ（V の波形と同じ区間の A）を案内で隠さない。V の段は状態の行が言う。
        && ! (state.comparisonSlot == 1 && state.visualTimeline && state.visualTimeline->binding.overview
              && state.visualTimeline->binding.overview->waveform);
    if (state.pendingAudition.stage != reference_audition::PendingAuditionView::Stage::none)
    {
        result.heading = pendingAuditionHeading (state);
        if (state.pendingAudition.slot == 1 && !state.pendingAudition.waiting())
        {
            result.stoppedVersion = true;
            result.shown = state.separateComparisons && state.comparisonSlot == 1
                && state.osAccess != os_access::State::unowned && !state.bSelected
                && !isBlindSession (state.blindPhase);
            result.detail = versionStoppedText (state).fromFirstOccurrenceOf (" / ", false, false);
            return result;
        }
        if (const auto* stoppedCheck = checkStoppedFileLine (state))
        {
            result.detail = stoppedCheck;
            return result;
        }
        using Stage = reference_audition::PendingAuditionView::Stage;
        const auto& pending = state.pendingAudition;
        if (const auto* stoppedB = referenceStoppedFileLine (pending.slot == 3
            && (pending.stage == Stage::sourceChanged || pending.stage == Stage::startFailed),
            pending.reasonCode.toRawUTF8()))
        {
            // The footer already knows the specific B-file recovery. Keep the same action
            // in the guide, instead of suggesting that an unreadable file be selected again.
            result.detail = juce::String (stoppedB) + "\nA stays live.";
            return result;
        }
        const auto& reason = state.pendingAudition.reasonCode;
        if (state.pendingAudition.slot == 2 && state.pendingAudition.waiting()
            && (reason == "reference_follow_past_end" || reason == "reference_follow_before_start"))
        {
            result.detail = pendingAuditionText (state);
            return result;
        }
        result.detail = state.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::sourceLevelUnavailable
            ? juce::String ("Prepare this source in Kirin OS. A stays live.")
            : pendingAuditionReason (state) + " / "
            + (state.pendingAudition.waiting() ? "A stays live until ready. Press A to cancel."
                                              : "A stays live. Choose the source again.");
        return result;
    }
    if (! state.libraryReceived)
    {
        const auto step = state.osOnline ? SourceStep::waitingForKirinOs : SourceStep::openKirinOs;
        result.heading = stageHeading (step, 2);
        result.detail = stageOf (step).detail;
        return result;
    }
    const bool version = state.comparisonSlot == 1;
    const auto first = !state.aAvailable ? SourceStep::playDaw
        : version ? result.version : result.check;
    // After confirmed APP END, passive C stays in its own row and tooltip.
    // A genuine C action (including the explicit wait above) still wins.
    const bool passiveCheck = first == SourceStep::preparing || first == SourceStep::savedChoiceUnavailable;
    if (result.shown && ! version && passiveCheck && state.transportPlaying
        && state.playbackWait == PlaybackWait::unknown && state.audibleComparisonSlot == 0 && state.switchingSlot == 0)
    {
        if (state.appEndReturnedToA)
        {
            result.heading = "Your mix, live from the DAW";
            result.detail = "Playing";
            return result;
        }
        if (first == SourceStep::preparing && ! state.candidatePreparationPending
            && state.appPickerGuideLine != AppPickerGuideLine::ordinary)
        {
            if (state.appPickerGuideLine == AppPickerGuideLine::waitForDaw)
            {
                result.heading = "Waiting for DAW output";
                result.detail = "Check DAW playback and output";
            }
            else
            {
                result.heading = "Choose an app to start";
                result.detail = "Press APP to choose an app.";
            }
            return result;
        }
    }
    result.heading = stageHeading (first, version ? 1 : 2);
    result.detail = stageOf (first).detail;
    if (first == SourceStep::playDaw && state.playbackWait != PlaybackWait::unknown)
    {
        const juce::String line (playbackWaitText (state.playbackWait));
        result.heading = line.upToFirstOccurrenceOf (" / ", false, false);
        result.detail = line.fromFirstOccurrenceOf (" / ", false, false);
    }
    // 断られた理由のコードを残す（2026-10-18。知らない理由も、コードで Kirin OS 側と照らせる）。
    if (const auto& code = version ? state.versionRejectionCode : state.checkRejectionCode;
        code.isNotEmpty() && kindOf (first) == StatusKind::unable)
        result.detail += " Reason code: " + code;
    return result;
}
}

// 準備が進まないときは、待つ文のままにせず、分かっている理由と次の一手を言う（HyphaReferenceStallNotice.h）。
Guide guide (const State& state)
{
    auto result = stepGuide (state);
    if (state.comparisonSlot == 2 && ! state.checkGuideRequested && state.audibleComparisonSlot == 0
        && ! state.bSelected && ! isBlindSession (state.blindPhase)
        && (state.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::none || state.pendingAudition.slot == 2)
        // ライブラリが届いていない案内は C の準備ではないので、そのまま出す。
        && result.heading != "Open Kirin OS" && result.heading != "Receiving from Kirin OS")
    {
        result.suppressPreparationRows = true;
        if (state.appComparisonOwnsGuide) { result.shown = false; result.heading.clear(); result.detail.clear(); return result; }
        if (result.heading != "Choose an app to start" && result.heading != "Waiting for DAW output"
            && result.heading != "Your mix, live from the DAW")
        {
            result.heading = state.appEndReturnedToA ? "Your mix, live from the DAW" : state.aAvailable ? "A / DAW" : "Play the DAW";
            result.detail = state.aAvailable ? "Playing" : (state.playbackWait == PlaybackWait::unknown ? "Start DAW playback." : playbackWaitText (state.playbackWait));
        }
        return result;
    }
    const int slot = state.pendingAudition.stage != reference_audition::PendingAuditionView::Stage::none
        ? state.pendingAudition.slot : state.comparisonSlot == 1 ? 1 : 2;
    if (const auto notice = stallNotice (state, slot); notice.shown() && ! result.stoppedVersion)
    {
        result.heading = notice.heading;
        result.detail = notice.headingSaysWhy ? notice.next : notice.why + "\n" + notice.next;
        if (slot == state.comparisonSlot && preparationFailed (state.rolePreparation))
        {
            result.missingSlot = slot;
            result.analysisFailed = state.rolePreparation.reason == "analysis_failed";
        }
    }
    return result;
}

void Component::syncSourceButtons()
{
    // Side by side, B and C stay clickable while they cannot be heard; the one-slot page keeps B
    // disabled until it is ready.
    const bool versionAudible = canHearVersion (current), checkAudible = canHearCheck (current);
    const bool bQueue = canQueueSource (current, true), cQueue = canQueueSource (current, false);
    const bool waiting = current.pendingAudition.waiting();
    // 予約（DAW の再生を待つ）は色で示し、何を待つかは状態の行が言う（「V...」は文字が切れたように見えた。2026-10-04）。
    bButton.setButtonText ("V");
    cButton.setButtonText ("C");
    bButton.setAttention ((waiting && current.pendingAudition.slot == 1) || current.switchingSlot == 1);
    cButton.setAttention ((waiting && current.pendingAudition.slot == 2) || current.switchingSlot == 2);
    unavailable::set (bButton, current.separateComparisons || versionAudible, unavailableText (current, true));
    bButton.setReady (! current.separateComparisons || versionAudible || bQueue);
    bButton.setTooltip (bQueue ? "Queue V for DAW playback. A stays live until ready; press A to cancel."
        : ! current.separateComparisons || versionAudible
        ? help_text::versionMixContext : unavailableText (current, true));
    cButton.setReady (checkAudible || cQueue);
    cButton.setTooltip (cQueue ? "Queue C for DAW playback. A stays live until ready; press A to cancel."
        : (checkAudible || ! current.checkGuideRequested) ? help_text::checkPurpose : unavailableText (current, false));
    guideShown = guide (current).shown;
}

bool Component::explainUnavailable (bool version)
{
    if (current.separateComparisons && onSelectVisualSlot) onSelectVisualSlot (version ? 1 : 2);
    const bool audible = version ? ! current.separateComparisons || canHearVersion (current)
                                 : canHearCheck (current);
    if (audible || canQueueSource (current, version)) return false;
    if (onExplain) onExplain (unavailableText (current, version));
    return true;
}

void Component::paintSourceHints (juce::Graphics& g) const
{
    // One of B and C can be heard and the other cannot: what the other needs, after its label.
    const juce::Graphics::ScopedSaveState saved (g);
    const auto shown = guide (current);
    const auto font = labelFont (presentationContext, typography::TextRole::unit,
                                 typography::Composition::information);
    g.setFont (labelFont (presentationContext, typography::TextRole::unit,
                          typography::Composition::information));
    for (const auto& [box, step, label] : { std::tuple { &versionBox, shown.version, "V / VERSION" },
                                            std::tuple { &checkBox, shown.check, "C / CHECK" } })
    {
        // An empty B / VERSION already reads "Choose Version".
        if ((box == &checkBox && ! current.checkGuideRequested)
            || step == SourceStep::ready || step == SourceStep::chooseVersion || ! selectionVisible (*box))
            continue;
        auto row = box->getBounds().withY (box->getY() - 17).withHeight (15).withTrimmedRight (4);
        row.removeFromLeft (juce::roundToInt (text_style::shownWidth (font, label)) + 12);
        g.setColour (markColour (markFor (step)));
        text_style::drawEllipsized (g, stepText (step), row, juce::Justification::centredLeft);
    }
}

juce::String unavailableText (const State& state, bool version)
{
    const auto shown = guide (state);
    const auto step = ! state.libraryReceived ? (state.osOnline ? SourceStep::waitingForKirinOs : SourceStep::openKirinOs)
        : version ? shown.version : shown.check;
    return juce::String (version ? "V: " : "C: ") + stepText (step);
}

GuideFit paintGuide (juce::Graphics& g, juce::Rectangle<int> area, const Guide& shown,
                     presentation::Context context)
{
    using typography::TextRole;
    GuideFit fit;
    const bool full = observatory::isFullDensity (context.density);
    const bool inspection = context.density == observatory::Density::inspection;
    const auto headingRole = full ? TextRole::sectionTitle : TextRole::status;
    reference_metric_painter::paintPanel (g, area.toFloat(), 0.72f);
    const bool tightFull = full && context.logicalWidth >= 1000 && area.getHeight() <= 330;
    auto content = area.reduced (inspection ? 18 : full ? 14 : 7, inspection ? 14 : full ? 8 : 4);
    // Keep the r5 role rhythm and use the existing open space below it for the wrapped note.
    if (tightFull) content.setBottom (area.getBottom() - 2);
    if (shown.stoppedVersion && !full)
    {
        // The stopped role and its recovery action take priority over role-summary rows.
        const auto message = shown.heading + " / " + shown.detail;
        const auto font = guideFont (context, TextRole::body);
        const bool single = text_style::shownWidth (font, message) <= static_cast<float> (content.getWidth());
        const auto height = single ? juce::roundToInt (std::ceil (font.getHeight()))
                                   : wrappedHeight (message, font, content.getWidth());
        fit.heading = fit.detail = height <= content.getHeight();
        g.setColour (COL_TEXT_SECONDARY.interpolatedWith (COL_NORMAL, .28f));
        g.setFont (minimumLabelFont (guideFont (context, TextRole::body), 15.0f));
        if (single) text_style::drawEllipsized (g, message, content, juce::Justification::topLeft);
        else text_style::drawLines (g, message, content, juce::Justification::topLeft, 4);
        return fit;
    }
    // Measure the same localized wrapping that is drawn; preserve the heading
    // in full at narrow widths without shrinking the type or hiding the reason.
    const auto headingFont = guideFont (context, headingRole);
    const auto singleHeight = lineOf (context, headingRole);
    const bool oneLine = text_style::shownWidth (headingFont, shown.heading) <= float (content.getWidth());
    const auto headingHeight = oneLine ? singleHeight : wrappedHeight (shown.heading, headingFont, content.getWidth());
    fit.heading = content.getWidth() > 0 && headingHeight > 0 && headingHeight <= content.getHeight();
    const auto heading = content.removeFromTop (fit.heading ? headingHeight : singleHeight);
    g.setColour (COL_OBSERVATORY_VALUE);
    g.setFont (minimumLabelFont (headingFont, 15.0f));
    if (fit.heading && ! oneLine)
        text_style::drawLines (g, shown.heading, heading, juce::Justification::topLeft, 4);
    else
        text_style::drawEllipsized (g, shown.heading, heading, juce::Justification::centredLeft);
    content.removeFromTop (full ? 4 : 1);

    // Why, whole when it fits and as one line when it does not.
    const auto bodyFont = guideFont (context, TextRole::body, context.logicalWidth >= 1000 ? 21.f : 15.f);
    const auto detail = detailForWidth (shown.detail, bodyFont, content.getWidth());
    const auto detailHeight = wrappedHeight (detail, bodyFont, content.getWidth());
    fit.detail = detailHeight <= content.getHeight();
    g.setColour (full ? COL_NORMAL : COL_TEXT_SECONDARY);
    g.setFont (minimumLabelFont (bodyFont, context.logicalWidth >= 1000 ? 21.f : 15.f));
    if (fit.detail)
        text_style::drawLines (g, detail, content.removeFromTop (detailHeight),
                               juce::Justification::topLeft, 4);
    else if (content.getHeight() >= juce::roundToInt (bodyFont.getHeight())) // never past the panel onto the status line
        text_style::drawEllipsized (g, detail, content.removeFromTop (juce::jmin (
            content.getHeight(), juce::jmax (lineOf (context, TextRole::body),
            juce::roundToInt (std::ceil (bodyFont.getHeight() + 2.f))))), juce::Justification::centredLeft);
    content.removeFromTop (inspection ? 12 : 4);

    // A, B, C, V in button order. Drop A first (the heading says what it needs), then V;
    // C を選ぶ前は行を出さない。A・B・C・V の使い方の 1 文だけは残す（広い面を空けない）。
    if (shown.suppressPreparationRows && full)
    {
        const juce::String use ("Press A, B, C or V to switch audio and open its page. The audition level is shown while listening.");
        const auto useFont = guideFont (context, TextRole::body, context.logicalWidth >= 1000 ? 21.f : 16.f);
        const auto height = wrappedHeight (use, useFont, content.getWidth()) + 2;
        if (height <= content.getHeight())
        {
            g.setColour (COL_TEXT_SECONDARY);
            g.setFont (minimumLabelFont (useFont, context.logicalWidth >= 1000 ? 21.f : 16.f));
            text_style::drawLines (g, use, content.removeFromTop (height), juce::Justification::topLeft, 3);
        }
    }
    if (shown.suppressPreparationRows) return fit;
    // with only two rows, keep B's new explanation and C.
    const auto maxRowFont = juce::jmax (guideFont (context, TextRole::action, roleFloor).getHeight(),
                                      guideFont (context, TextRole::body, roleFloor).getHeight());
    const auto inkRow = juce::roundToInt (std::ceil (maxRowFont + 2.f));
    const auto rowHeight = juce::jmax (lineOf (context, TextRole::body),
        juce::jmax (inspection ? 26 : full ? 22 : 20, inkRow));
    const juce::String missing (shown.analysisFailed ? "Cannot analyze the file" : "Cannot find the file");
    const Row rows[] {
        { "A", "Your mix, live from the DAW", shown.playing ? "Playing" : "Stopped",
          shown.playing ? Mark::ready : Mark::action },
        { "B", "A Reference song, from Kirin OS", stepText (shown.reference),
          markFor (shown.reference) },
        { "C", "The source of a Check, from Kirin OS", shown.missingSlot == 2 ? missing : stepText (shown.check),
          shown.missingSlot == 2 ? Mark::action : markFor (shown.check) },
        { "V", "A Version of this song, from Kirin OS", stepText (shown.version),
          markFor (shown.version) },
    };
    // A long role and reason use separate lines; retain only whole rows in the available height.
    const auto heightFor = [&] (int index) { return rowHeight * (stackRow (rows[index], context, content.getWidth()) ? 2 : 1); };
    const auto footnote = juce::String ("Press A, B, C or V to switch audio and open its page. "
                                      "The audition level is shown while listening.");
    const auto footnoteFont = guideFont (context, TextRole::body, context.logicalWidth >= 1000 ? 21.f : 16.f);
    const auto footnoteHeight = full ? wrappedHeight (footnote, footnoteFont, content.getWidth()) + 2 : 0;
    // On a short full page buy room with spacing, not a smaller font or an omitted instruction.
    const auto rowsFitting = [&] (int reserved) {
        for (int n = 4; n >= 2; --n)
        {
            int needed = 0;
            const auto first = n == 4 ? 0 : 1;
            for (int index = first; index < first + n; ++index) needed += heightFor (index);
            if (needed <= content.getHeight() - reserved) return n;
        }
        return 1;
    };
    const auto whileKeepingFootnote = rowsFitting (tightFull ? footnoteHeight + 3 : 0);
    const auto count = whileKeepingFootnote >= 2 ? whileKeepingFootnote : rowsFitting (0);
    const auto first = count == 4 ? 0 : 1;
    // At the compact sizes a row is its letter and step only. A step wider than the row (a long
    // Japanese step with the platform's font) leaves the rows out: the heading and reason stay.
    const auto stepFits = [&] (int index)
    {
        if (observatory::isFullDensity (context.density)) return true;
        return text_style::shownWidth (guideFont (context, TextRole::body, stateFloor), rows[index].state)
            <= static_cast<float> (content.getWidth() - 34);
    };
    if (count < 2)
        return fit;
    for (auto index = first; index < first + count; ++index)
        if (! stepFits (index)) return fit;
    fit.rowCount = count;
    for (auto index = first; index < first + count; ++index)
        fit.rows = paintRow (g, content.removeFromTop (heightFor (index)), rows[index], context) && fit.rows;

    // How to use them, at the full sizes.
    // 2026-10-04：VIEW の行は B-1174 で外した（見せる比較は開いている役の画面が決める）。
    if (! full || content.getHeight() < footnoteHeight)
        return fit;
    content.removeFromTop (juce::jlimit (0, tightFull ? 4 : 12, content.getHeight() - footnoteHeight));
    fit.footnote = true;
    g.setColour (COL_TEXT_SECONDARY.interpolatedWith (COL_NORMAL, .58f));
    g.setFont (minimumLabelFont (footnoteFont, context.logicalWidth >= 1000 ? 21.f : 16.f));
    text_style::drawLines (g, footnote, content.removeFromTop (footnoteHeight),
                           juce::Justification::topLeft, 3);
    return fit;
}
}
