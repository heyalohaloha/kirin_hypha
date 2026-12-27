#include "MeasureLayout.h"
#include "../HyphaCurveRuns.h"
#include "AutoEndCopy.h"
#include "AutoResultHeading.h"
#include "AutoNarrowChoice.h"
#include "AutoGainCardDetail.h"
#include "AutoCardWords.h"
#include "MeasuredChannel.h"
#include "SignalPartialStatus.h"
#include "MeasureFrequencyText.h"
#include "AutoResponseHero.h"
#include "AutoResultHitTest.h"
#include <limits>
namespace hypha::measure_face
{
namespace plot
{
#include "AutoResponseHeroPainter.h"
juce::String stageLabel (SessionStage s)
{
    switch (s)
    {
        case SessionStage::idle:       return "AUTO";
        case SessionStage::preparing:  return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"確認中") : juce::String ("Checking");
        case SessionStage::measuring:  return "MEASURING";
        case SessionStage::refining:   return "REFINING";
        case SessionStage::history:    return "HISTORY"; // 名はどの言葉でも同じ
        case SessionStage::complete:   return "AUTO RESULTS";
        case SessionStage::stopped:    return "STOPPED";
        case SessionStage::failed:     return "STOPPED";
    }
    return {};
}
juce::String inventoryLabel (const juce::String& name)
{
    if (i18n::current() == i18n::Language::japanese)
    {
        const char* jp[] = { u8"遅延", u8"振幅", u8"ダイナミクス", u8"歪み", u8"ステレオ", u8"ラウドネス" };
        for (int i = 0; i < 6; ++i)
            if (name == MeasureLayout::inventoryTitle (i)) return juce::String::fromUTF8 (jp[i]);
    }
    const bool jp = i18n::current() == i18n::Language::japanese;
    if (name == "SYNC") return jp ? juce::String::fromUTF8 (u8"時間差") : juce::String ("Timing difference");
    if (name == "H1") return jp ? juce::String::fromUTF8 (u8"応答の推定") : juce::String ("Response estimate");
    if (name == "STATIC") return jp ? juce::String::fromUTF8 (u8"出力レベル") : juce::String ("Output level");
    return i18n::tr (name);
}
inline juce::String detailStateLabel (const juce::String& state)
{
    if (state.startsWith ("P50  n="))
        return i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"中央値・") + state.substring (7) + juce::String::fromUTF8 (u8"回")
            : "Median (" + state.substring (7) + ")";
    return i18n::tr (state == "BELOW PRE OR VARYING" ? juce::String ("Below PRE/varies") : state); // fits a card
}
// The same two counts, from the whole sentence down to one total, for narrower slots.
enum class Gaps { full, sentence, brief, total };
juce::String missingLabel (const AutoSnapshot& a, Gaps form)
{
    if (a.stage != SessionStage::complete || ! a.status.startsWith ("PARTIAL ")) return {};
    const auto all = a.status.substring (8).upToFirstOccurrenceOf (" ", false, false);
    if (all.isEmpty() || ! all.containsOnly ("0123456789") || ! all.containsAnyOf ("123456789")) return {};
    const bool jp = i18n::current() == i18n::Language::japanese;
    // Two different things, each named only when it happened: the test found
    // nothing to measure, or (every other or unfamiliar absence) it was unread.
    const int absent = juce::jlimit (0, all.getIntValue(), a.unfound);
    const juce::String n (all.getIntValue() - absent);
    if (form == Gaps::total) return i18n::tr ("Gaps {count}").replace ("{count}", all);
    if (form == Gaps::brief)
    {
        const auto unread = i18n::tr ("Unread {count}").replace ("{count}", n);
        if (absent == 0) return unread;
        return i18n::tr ("Nothing to measure {count}").replace ("{count}", juce::String (absent))
             + (n == "0" ? juce::String() : " / " + unread);
    }
    auto text = i18n::tr ("Unread items {count}").replace ("{count}", n);
    if (absent > 0) text = i18n::tr ("Items with nothing to measure {count}").replace ("{count}", juce::String (absent))
                         + (n == "0" ? juce::String() : "  /  " + text);
    if (a.status.contains ("CPU STATE UNKNOWN"))
    {
        const auto reason = loadTimeReason (a.status);
        // Alone, the reason says it all: the count before it would push it off the line.
        const auto why = i18n::tr (loadTimeKey (reason));
        if (form == Gaps::full) text = reason == "THREAD" && absent == 0 && n == "1" ? why : text + "  /  " + why;
    }
    else if (a.status.contains ("HW UNCALIBRATED"))
        text += jp ? juce::String::fromUTF8 (u8"   機器未校正") : "   HW uncalibrated";
    else if (a.status.contains ("BELOW PRE OR VARYING"))
        text += jp ? juce::String::fromUTF8 (u8"   PRE 以下／変動") : "   BELOW PRE OR VARYING";
    else if (a.status.contains ("IMD") || a.status.contains ("ALIAS"))
        text += jp ? juce::String::fromUTF8 (u8"   対照未確認") : "   UNCERTAIN";
    return text;
}
juce::String fittedMissing (const AutoSnapshot& a, Gaps first, const juce::Font& face, int room)
{
    for (int form = static_cast<int> (first); form < static_cast<int> (Gaps::total); ++form)
    {
        const auto text = missingLabel (a, static_cast<Gaps> (form));
        if (text_style::shownWidth (face, text) <= float (room)) return text;
    }
    return missingLabel (a, Gaps::total);
}
// After a finished run the DAW is simply stopped: where the whole line would be
// cut, the PRE part alone stays readable.
juce::String fittedPath (const juce::String& path, const juce::Font& face, int room)
{
    const auto pre = path.indexOf ("PRE");
    if (pre <= 0 || text_style::shownWidth (face, path) <= float (room)
        || ! path.startsWith (i18n::tr ("DAW: STOPPED"))) return path;
    return path.substring (pre);
}
#include "AutoInventoryCard.inc"
}
void paintAuto (juce::Graphics& g, const presentation::Context& c, const MeasurePresentation& view,
                const MeasureLayout& layout, bool resultCanBeSaved)
{
    using namespace plot;
    const auto& a = view.automatic;
    const int up = faceUp (c);
    const bool paintCards = layout.drawsInventory() || (a.rows.empty() && layout.drawsCategoryOverview());
    auto top = layout.header;
    juce::String detail;
    if (a.extra > 0)
        detail = i18n::current() == i18n::Language::japanese
               ? juce::String::fromUTF8 (u8"    追加 ") + juce::String (a.extra) + juce::String::fromUTF8 (u8" 点")
               : "    " + juce::String (a.extra) + (a.extra == 1 ? " extra point" : " extra points");
    // A finished series can still contain missing recipes. The first count
    // denotes observed results, not successful output or all planned points.
    const auto counted = i18n::current() == i18n::Language::japanese
        ? juce::String::fromUTF8 (u8"測定済み ") : juce::String ("Measured ");
    // While it runs, the header also names the list being measured.
    const juce::String list (view.active() && ! view.autoBodyIncomplete ? (view.autoQuickPlan ? "QUICK" : "FULL") : "");
    const auto progress = ! view.autoBodyIncomplete && a.decided > 0
        ? (list.isEmpty() ? juce::String() : list + "  ") + counted + juce::String (a.measured) + " / "
          + juce::String (a.decided) + detail : list;
    const auto path = view.pathState.isEmpty() ? i18n::tr ("DAW: UNKNOWN / PRE: UNKNOWN") : view.pathState;
    const auto missing = missingLabel (a, layout.compactInventory ? Gaps::sentence : Gaps::full);
    const auto heading = autoHeading (view.autoBodyIncomplete, a.hasInterruptedResults(), missing.isNotEmpty());
    const bool familyNotice = view.stoppedFamilyNotice && heading == AutoHeading::ordinary && ! view.active()
        && a.stage != SessionStage::complete;
    const auto saveCopy = autoInterruptedSaveCopy (heading, resultCanBeSaved && a.fileToken != 0, a.resumable, a.resumeOnRelease);
    const auto status = heading == AutoHeading::noResult ? i18n::tr (MeasureLayout::autoBodyNoSavedResult())
        : saveCopy != nullptr ? i18n::tr (saveCopy)
        : view.active() && a.status.isNotEmpty() ? localStatus (a.status) : path;
    // A plan is not an observed time left. A temporarily missing estimate
    // must never resurrect a prior run's count or imply this run ended.
    const bool running = view.active() && ! view.autoBodyIncomplete && view.nextStartReason.isEmpty()
        && ! a.status.startsWith ("BLOCKED ");
    const bool itemBody = running && heading == AutoHeading::ordinary
        && (a.stage == SessionStage::measuring || a.stage == SessionStage::refining
            || a.stage == SessionStage::history);
    const auto current = view.currentAutoItem.visibleDuringBody (itemBody, a.run);
    const auto item = current ? juce::String::fromUTF8 (i18n::current() == i18n::Language::japanese
        ? current->name->ja : current->name->en) : juce::String {};
    const auto eta = view.autoEta.presentationMinutes();
    const auto timing = auto_narrow::timing (running, eta, a.measured, view.autoPlanMinutes);
    const auto estimate = [&] (bool compact) -> juce::String {
        using Time = auto_narrow::Time;
        if (timing == Time::none) return {};
        if (timing == Time::plan)
            return i18n::tr (compact ? "Plan: {minutes} min" : "Plan: about {minutes} min")
                .replace ("{minutes}", juce::String (view.autoPlanMinutes));
        if (timing == Time::updating) return i18n::tr (compact ? juce::String::fromUTF8 (u8"Time left: …") : juce::String ("Time left: updating"));
        // A stable estimate can exceed the plan while the rounded number still
        // has its one-minute anti-jitter hold. Do not present that as the plan.
        if (eta <= view.autoPlanMinutes && view.autoEta.exceedsNominalPlanMinutes (view.autoPlanMinutes))
            return i18n::tr (compact ? "Over {minutes} min left"
                                      : "Estimated time left: over {minutes} min")
                .replace ("{minutes}", juce::String (view.autoPlanMinutes));
        return i18n::tr (view.autoEta.strictlyUnderOneMinute() ? (compact ? "Under 1 min left" : "Estimated time left: under 1 min")
                                  : (compact ? "{minutes} min left" : "Estimated time left: {minutes} min"))
            .replace ("{minutes}", juce::String (view.autoEta.displayMinutes()));
    };
    const auto estimateIfFits = [&] (Box room, float height, const juce::String& ordinary) {
        if (! running) return ordinary;
        const auto face = labelFont (labelFont (c, typography::TextRole::readout,
                                                typography::Composition::visualization), height);
        const auto longTime = estimate (false), shortTime = estimate (true);
        for (const auto& text : { ordinary.isEmpty() ? longTime : longTime + "   " + ordinary, longTime, shortTime })
            if (auto_narrow::fitTime (room.getWidth(), text_style::shownWidth (face, text))) return text;
        return ordinary;
    };
    const auto preserveWithItem = [&] (Box room, float height, const juce::String& original) {
        if (item.isEmpty() || room.isEmpty()) return original;
        const auto added = original.isEmpty() ? item : original + "   " + item;
        const auto face = labelFont (labelFont (c, typography::TextRole::readout,
                                                typography::Composition::visualization), height);
        return auto_narrow::fitTime (room.getWidth(), text_style::shownWidth (face, added)) ? added : original;
    };
    if (! paintCards)
    {
        if (running) label (g, c, preserveWithItem (top, 12, estimateIfFits (top, 12, {})), top, gold, 12);
        return;
    }
    const bool terminalResult = a.stage == SessionStage::complete && ! view.autoBodyIncomplete;
    const auto stageTitle = familyNotice ? i18n::tr ("No stopped test")
        : heading == AutoHeading::noResult ? i18n::tr (MeasureLayout::autoBodyIncomplete())
        : heading == AutoHeading::interrupted ? i18n::tr (layout.compactInventory ? "Partial" : "Run interrupted")
        : terminalResult
            ? i18n::tr (terminalAutoResultTitleKey (false))
            : stageLabel (a.stage);
    const auto next = [&] (juce::Rectangle<int> available) {
        if (familyNotice) return i18n::tr ("Use SOUND");
        if (view.nextStartReason.isEmpty()) return juce::String {};
        // The full reason is still available through the disabled action's
        // description/tooltip when the inventory has only a narrow heading.
        const auto font = labelFont (c, typography::TextRole::action);
        const auto prefix = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"次の測定：") : juce::String ("Next run: ");
        const auto action = view.nextStartReason.replace ("\n", " / ");
        const auto text = prefix + action;
        if (text_style::shownWidth (font, text) <= available.getWidth()) return text;
        // The next action is still useful when just its "Next run" prefix
        // exceeds the available width. Keep the full notice in the tooltip.
        if (text_style::shownWidth (font, action) <= available.getWidth()) return action;
        return i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"次の測定は開始できません") : juce::String ("Next run is blocked");
    };
    // Before the first measured point, use QUICK's empty response axes. The
    // selected plan is a visual promise, not a receipt or a new start condition.
    const bool quickPreview = view.autoQuickPlan && ! a.decided && ! a.measured && a.points.empty()
        && heading == AutoHeading::ordinary && ! familyNotice && ! view.muteNotice
        && (a.stage == SessionStage::idle || a.stage == SessionStage::preparing);
    int headerRoom = 0; // width left for the header's middle sentence on a large face
    bool headerShowsSameTime = false; // display-only, exact already-shown ETA
    if (layout.compactInventory)
    {
        auto line = top.removeFromTop (12);
        if (line.getWidth() >= 300)
            label (g, c, juce::String::fromUTF8 (u8"LEVEL × FREQ"), line.removeFromLeft (96), gold, 12);
        const auto blocked = next (top);
        const bool brief = briefReasonOnHeader (view, layout);
        const bool stallCaption = a.endedOnItsOwn() && ! view.active() && view.shortReason.isNotEmpty()
            && view.shortReason == autoEndShortReason (autoEndKind (static_cast<signal_product::wait_cause::Cause> (a.endCause)), i18n::current() == i18n::Language::japanese,
                                                       a.endChannels);
        const auto caption = stallCaption ? view.shortReason : brief ? view.shortReason
            : !view.autoBodyIncomplete && a.status.startsWith ("BLOCKED ") && view.disabledReason.isNotEmpty()
            ? view.disabledReason : status;
        const auto font = labelFont (labelFont (c, typography::TextRole::readout,
                                               typography::Composition::visualization), 12.f);
        const auto pathFont = labelFont (c, typography::TextRole::body, typography::Composition::visualization);
        const auto width = [] (const juce::Font& face, const juce::String& value) {
            return int (std::ceil (text_style::shownWidth (face, value))) + 2;
        };
        const auto count = ! view.autoBodyIncomplete && a.decided > 0
            ? (list.isEmpty() ? juce::String() : list + " ") + juce::String (a.measured) + "/" + juce::String (a.decided) : list;
        const auto pre = caption.indexOf ("PRE");
        const auto first = pre > 0 ? caption.substring (0, pre).trimEnd() : juce::String {};
        const auto second = pre > 0 ? caption.substring (pre) : juce::String {};
        const bool splitPath = ! running && blocked.isEmpty() && missing.isEmpty() && caption == path
            && first.startsWith ("DAW") && width (font, caption) > top.getWidth()
            && width (font, stageTitle) + width (pathFont, first)
                + (count.isEmpty() ? 0 : width (font, count)) <= line.getWidth()
            && width (pathFont, second) <= top.getWidth();
        const auto drawPath = [&] (const juce::String& value, Box area) {
            g.setColour (muted);
            g.setFont (labelFont (pathFont, pathFont.getHeight()));
            text_style::drawText (g, value, area, juce::Justification::centredLeft, false);
        };
        const auto shownTitle = terminalResult && width (font, stageTitle) + width (font, count) > line.getWidth()
            ? i18n::tr (terminalAutoResultTitleKey (true)) : stageTitle;
        const auto titleWidth = splitPath || view.autoBodyIncomplete || terminalResult ? width (font, shownTitle) : 74;
        if (const auto titleBox = line.removeFromLeft (titleWidth); ! (running && estimateIfFits (top, 12, caption).contains (shownTitle))) // 下の文と同じ語は繰り返さない。
            label (g, c, shownTitle, titleBox, gold, 12);
        if (splitPath) drawPath (first, line.removeFromLeft (width (pathFont, first)));
        if (count.isNotEmpty()) label (g, c, count, line, cyan, 12, juce::Justification::centredRight);
        if (splitPath) drawPath (second, top);
        else label (g, c, stallCaption ? caption : heading == AutoHeading::gaps ? fittedMissing (a, Gaps::sentence, font, top.getWidth())
                    : preferCurrentAutoSummary (heading) ? status : blocked.isNotEmpty() ? blocked
                    : preserveWithItem (top, 12, estimateIfFits (top, 12, caption == path ? fittedPath (path, font, top.getWidth()) : caption)),
                    top, missing.isNotEmpty() || blocked.isNotEmpty() || running || brief || stallCaption ? gold : muted, 12);
    }
    else
    {
        const auto countFont = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), float (14 + up));
        const auto knownResult = heading == AutoHeading::gaps || heading == AutoHeading::interrupted;
        const auto headlineCount = knownResult && detail.isNotEmpty() ? progress.dropLastCharacters (detail.length()) : progress;
        // Size the count to its own text so the DAW / PRE state beside it is not cut short.
        const auto listWidth = list.isEmpty() ? 0 : int (std::ceil (text_style::shownWidth (countFont, list + "  ")));
        const auto countWidth = headlineCount.isEmpty() ? 0 : juce::jmin ((knownResult || detail.isEmpty() ? 180 : 246) + 16 * up + listWidth,
            int (std::ceil (text_style::shownWidth (countFont, headlineCount))) + 24);
        juce::String timingWords; const auto timingBox = running ? top.removeFromLeft (juce::jmin (224 + 16 * up, top.getWidth())) : Box {}; // 左と同じ語は右で繰り返さない。
        if (running)
        {
            const auto words = timingWords = estimateIfFits (timingBox, float (14 + up), status);
            faceLabel (g, c, words, timingBox, gold, 14);
            const auto sameTime = estimate (true), longTime = estimate (false);
            headerShowsSameTime = sameTime.isNotEmpty() && (words == sameTime || words == longTime)
                && ! timingBox.isEmpty();
        }
        else
        {
            // The plot's name gives way before a result sentence is cut; a finished run names its state there.
            const auto name = terminalResult ? stageTitle
                : ! quickPreview && ! response_hero::applies (a) ? juce::String::fromUTF8 (u8"LEVEL × FREQ")
                : i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"全帯域の応答") : juce::String ("Response");
            const auto middle = heading == AutoHeading::gaps ? missingLabel (a, up > 0 ? Gaps::sentence : Gaps::brief)
                              : preferCurrentAutoSummary (heading) ? status : juce::String();
            const auto need = int (std::ceil (text_style::shownWidth (countFont, middle))) + 4;
            const auto spare = top.getWidth() - layout.rail.getWidth() - countWidth;
            const auto nameFont = labelFont (labelFont (c, typography::TextRole::readout,
                                                        typography::Composition::visualization), float (18 + up));
            const auto nameWidth = int (std::ceil (text_style::shownWidth (nameFont, name))) + 6;
            const int wide = 136 + 10 * up;
            const auto slot = terminalResult ? juce::jmin (nameWidth, spare)
                : middle.isEmpty() || need <= spare - wide ? wide : need <= spare - nameWidth ? nameWidth : 0;
            if (slot > 0) faceLabel (g, c, name, top.removeFromLeft (slot), gold, 18);
        }
        const auto titleArea = top.removeFromRight (terminalResult ? 0 : layout.rail.getWidth());
        const auto shownTitle = terminalResult && text_style::shownWidth (countFont, stageTitle) > titleArea.getWidth()
            ? i18n::tr (terminalAutoResultTitleKey (true)) : stageTitle;
        if (! titleArea.isEmpty() && ! timingWords.contains (shownTitle)) faceLabel (g, c, shownTitle, titleArea, gold, 14);
        faceLabel (g, c, headlineCount, top.removeFromRight (countWidth).reduced (10, 0),
               cyan, 14, juce::Justification::centredRight);
        const auto middleRow = [&] (const juce::String& words, juce::Colour ink, juce::Justification align) {
            faceLabel (g, c, words, top, ink, 14, align);
        };
        headerRoom = top.getWidth();
        if (heading == AutoHeading::gaps)
            middleRow (fittedMissing (a, Gaps::full, countFont, top.getWidth()), gold, juce::Justification::centredRight);
        else if (preferCurrentAutoSummary (heading)) middleRow (status, muted, juce::Justification::centred);
        else if (const auto blocked = next (top); blocked.isNotEmpty())
            middleRow (blocked, gold, juce::Justification::centred);
        else if (! running)
            faceLabel (g, c, status == path ? fittedPath (path, countFont, top.getWidth()) : status, top, muted, 14,
                   juce::Justification::centred);
        else if (item.isNotEmpty())
            faceLabel (g, c, preserveWithItem (top, float (14 + up), {}), top, gold, 14, juce::Justification::centred);
    }
    if (layout.drawsTerrain() && (! a.rows.empty() || categoryOverviewFits (layout.rail.getHeight())))
    {
        surface (g, layout.main);
        if (quickPreview || response_hero::applies (a))
        {
            const auto figure = response_hero::figure (a);
            paintResponseHero (g, c, layout, figure, view.signal.selection.origin, a.stage == SessionStage::complete);
            if (figure.empty() && heading == AutoHeading::ordinary && ! familyNotice && ! view.muteNotice
                && (quickPreview || running))
            {
                const auto plot = response_hero::plane (layout, figure).plot.toNearestInt();
                const bool jp = i18n::current() == i18n::Language::japanese;
                const auto explanation = jp ? juce::String::fromUTF8 (u8"周波数ごとの変化量を表示します") : juce::String ("Shows how much the sound changes at each frequency");
                const auto waiting = stepWords (a.status).step < 3 ? i18n::tr ("Waiting for the first measured point") // still the quiet sounds
                    : view.autoPlanMinutes <= 0 ? i18n::tr ("It now runs to the end by itself")
                    : i18n::tr ("It now runs to the end by itself (about {minutes} min)").replace ("{minutes}", juce::String (view.autoPlanMinutes));
                if (plot.getHeight() >= 70 && plot.getWidth() >= 100)
                {
                    auto cue = plot.reduced (8).withHeight (54).translated (0, juce::jmax (0, plot.getHeight() / 4 - 27)); // clear of the 0 dB line
                    auto words = running ? (item.isNotEmpty() ? item : waiting) : explanation;
                    const auto face = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), float (18 + up));
                    if (! jp && text_style::shownWidth (face, words) > float (cue.getWidth()))
                    {
                        if (! running) words = "Gain (dB) by frequency (Hz)";
                        else if (item.isEmpty()) words = "Waiting for first point";
                    }
                    const auto size = text_style::shownWidth (face, words) <= float (cue.getWidth()) ? 18.f : 14.f;
                    faceLabel (g, c, words, cue.removeFromTop (28), gold, size, juce::Justification::centred);
                    const auto time = estimate (true);
                    if (time.isNotEmpty() && ! headerShowsSameTime)
                        faceLabel (g, c, time, cue, muted, 14, juce::Justification::centred);
                }
            }
        }
        else
            terrain (g, c, a, layout.chart, layout.compactInventory, view.signal.selection.origin,
                     current_item::terrainCue (itemBody, current));
    }
    // Large face: a CPU reason that does not fit beside the gap counts gets its own line over the plot.
    if (up > 0 && heading == AutoHeading::gaps && layout.drawsTerrain())
    {
        const auto counts = missingLabel (a, Gaps::sentence);
        const auto whole = missingLabel (a, Gaps::full);
        if (whole != counts && text_style::shownWidth (labelFont (labelFont (c, typography::TextRole::readout,
                typography::Composition::visualization), float (14 + up)), whole) > float (headerRoom))
            faceLabel (g, c, whole.substring (whole.startsWith (counts) ? counts.length() : 0).trimCharactersAtStart (" /"), // or the reason alone
                       layout.main.withHeight (22), gold, 13, juce::Justification::centred);
    }
    const auto first = juce::jmax (0, view.page) * layout.pageSize();
    const auto count = juce::jmin (layout.pageSize(), int (a.rows.size()) - first);
    if (count <= 0)
    {
        if (layout.drawsCategoryOverview())
            for (int i = 0; i < categoryCount; ++i)
            {
                const auto name = inventoryLabel (MeasureLayout::inventoryTitle (i));
                auto row = layout.categoryRow (i).reduced (1, 0);
                if (compactCategoryOverview (layout.rail.getHeight(), overviewCardMinimum))
                {
                    // One readable name per category before there is any result:
                    // do not quietly drop the bottom names when guidance grows.
                    g.setColour (grid);
                    g.drawHorizontalLine (row.getBottom(), float (row.getX()), float (row.getRight()));
                    faceLabel (g, c, name, row.reduced (3, 0), muted, 12);
                }
                else card (g, c, row, name, juce::String::fromUTF8 (u8"—"));
            }
    }
    for (int i = 0; i < count; ++i)
    {
        const auto& entry = a.rows[std::size_t (first + i)];
        const auto* measured = a.lookup (entry.origin);
        const auto box = layout.row (i, count);
        const bool show = entry.presentsReading (measured != nullptr);
        const auto bound = juce::String::fromUTF8 (u8"< −144 dBFS");
        const auto limited = show && (entry.state == bound || entry.state.endsWith (" " + bound));
        const auto state = limited ? entry.state.dropLastCharacters (bound.length()).trimEnd() : entry.state;
        const bool tone = show && entry.title == "DISTORTION" && state.startsWith ("THD ") && state.endsWith (" dBFS");
        const auto title = inventoryLabel (entry.title);
        const auto recordedScope = measured && entry.title != "STEREO"
            ? juce::String(measuredChannel(measured->selection.recipeCode, measured->selection.measuredChannels))
            : entry.measuredChannel;
        const auto scope = show && recordedScope.isNotEmpty() ? i18n::tr(recordedScope) : juce::String();
        const auto words = ! show ? std::optional<card_words::Words> {}
            : entry.title == "STEREO" ? card_words::stereo (a, entry, measured)
            : entry.title == "LOUDNESS" ? card_words::loudness (entry, measured)
            : entry.title == "DISTORTION" ? card_words::distortion (entry)
            : entry.title == "DYNAMICS" ? card_words::dynamics (entry) : card_words::delay (entry, state);
        if (words)
        {
            card (g, c, box, title, words->value, {}, false, words->line, {},
                  entry.title == "STEREO" ? entry.reading.substring (0, 3) : scope);
            continue;
        }
        // A previously stable fit never masks this latest provisional/missing step.
        if (entry.title == "DYNAMICS" && state != "STILL MOVING" && state != "TAIL UNREAD"
            && a.stage == SessionStage::complete && a.compressorEstimate)
        {
            const auto ratio = juce::String ((*a.compressorEstimate)[0], 1) + ":1";
            const auto threshold = juce::String ((*a.compressorEstimate)[1], 1) + " dBFS";
            const auto estimate = i18n::tr (a.compressorEstimateReference ? "Reference fit" : "Ratio estimate");
            const auto font = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), float (12 + up));
            const auto fits = [&] (const juce::String& text) {
                return text_style::shownWidth (font, displaySigns (text)) <= float (box.getWidth() - 14);
            };
            // Prefer one principal ratio with the exact threshold on its own detail line.
            if (box.getHeight() >= 45 + 3 * up && fits (ratio) && fits (threshold) && fits (estimate))
            {
                card (g, c, box, estimate, ratio, {}, false, {}, threshold, scope);
                continue;
            }
        }
        // A measured step or burst can have a percentage and a separate time.
        // Split the existing strings instead of rounding, truncating or inventing a value.
        if (show && ! limited // with a state too: "STEP 0.00 % / 0.000 ms" never fits one line of the rail
            && (entry.reading.startsWith ("STEP ") || entry.reading.startsWith ("BURST "))
            && entry.reading.contains (" / ") && entry.reading.endsWith (" ms"))
        {
            const auto prefix = entry.reading.upToFirstOccurrenceOf (" ", false, false);
            const auto value = entry.reading.fromFirstOccurrenceOf (" ", false, false)
                                 .upToFirstOccurrenceOf (" / ", false, false);
            const auto time = entry.reading.fromFirstOccurrenceOf (" / ", false, false);
            const bool jp = i18n::current() == i18n::Language::japanese;
            const auto kind = jp ? juce::String::fromUTF8 (prefix == "STEP" ? u8"ステップ応答" : u8"バースト応答")
                                 : (prefix == "STEP" ? juce::String ("Step response") : juce::String ("Burst response"));
            if (value.endsWith (" %"))
            {
                const bool tall = box.getHeight() >= 45 + 3 * up; const auto brief = jp ? juce::String::fromUTF8 (prefix == "STEP" ? u8"ステップ" : u8"バースト") : juce::String (prefix == "STEP" ? "Step" : "Burst");
                card (g, c, box, tall ? kind : brief, tall ? value : value + " / " + time, entry.trend, false, state.isEmpty() ? juce::String() : detailStateLabel (state), tall ? time : juce::String(), scope); continue;
            }
        }
        // Coverage is not completeness. Keep PARTIAL, even with 31/31 valid bins.
        if (show && entry.title == "STEREO" && state == "PARTIAL" && scope.isEmpty()
            && (entry.reading.startsWith ("L/R ") || entry.reading.startsWith ("M/S "))
            && ! entry.reading.contains (" XT ") && entry.reading.endsWith ("/31"))
        {
            card (g, c, box, title, entry.reading.substring (4), entry.trend, false,
                  i18n::tr (state), {}, entry.reading.substring (0, 3));
            continue;
        }
        if (entry.title == "AMPLITUDE" && show && ! limited && state.isEmpty() && measured != nullptr)
        {
            const auto& selected = measured->selection;
            const bool observed = measured->trial != 0 && selected.locked && ! selected.edited
                && selected.segments.size() == 1 && selected.segments.front().wave == Wave::sine;
            const auto hz = autoGainCardFrequency (a.stage == SessionStage::complete, observed, selected.recipeCode,
                                                   measured->varying, observed ? selected.segments.front().hz : 0.,
                                                   selected.sampleRate);
            if (hz)
            {
                const auto frequency = measuredFrequencyText (*hz, false);
                const auto font = labelFont (labelFont (c, typography::TextRole::readout,
                                             typography::Composition::visualization), float (12 + up));
                const auto width = [&] (const juce::String& text)
                {
                    return text_style::shownWidth (font, displaySigns (text));
                };
                if (autoGainCardDetailFits (box.getHeight() - 3 * up, float (box.getWidth() - 14),
                                            width (title), width (entry.reading == "-144.49 dBFS or lower" ? i18n::tr (entry.reading) : card_words::relative (entry)), width (frequency)))
                {
                    card (g, c, box, title, entry.reading == "-144.49 dBFS or lower" ? i18n::tr (entry.reading) : card_words::relative (entry), entry.trend, false, {}, frequency, scope);
                    continue;
                }
            }
        }
        card (g, c, box, limited && state.isNotEmpty() ? title + "   " + i18n::tr (state) : title,
              show ? (entry.reading == "-144.49 dBFS or lower" ? i18n::tr (entry.reading) : card_words::relative (entry)) : juce::String::fromUTF8 (u8"—"), show ? entry.trend : std::vector<float> {},
              limited, limited || tone ? juce::String() : detailStateLabel (state), tone ? state : juce::String(), scope);
    }
}
}
