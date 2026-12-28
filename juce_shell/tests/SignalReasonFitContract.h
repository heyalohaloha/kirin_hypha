#pragma once

#include "../src/HyphaFooterNoticeFont.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaStopReasonWrap.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/measure/SignalTerminalStatus.h"
#include <iostream>

namespace hypha::tests::language_contract
{
// A SIGNAL reason is drawn wrapped in the plan pane, so it is judged there: the smallest pane
// (300x200, a chosen plan, its family name above) holds it at the body size without shrinking.
inline bool signalReasonFitsItsPane (const juce::String& translation)
{
    observatory::View view (observatory::Role::post);
    view.setSize (300, 200);
    const auto layout = measure_face::MeasureLayout (view.autoContentBounds()).compactSelectedSignalPlan();
    auto room = layout.planPlot();
    if (room.getHeight() >= 32) room.removeFromTop (16);
    const auto font = labelFont (presentation::forEditor (300, 200), typography::TextRole::body);
    const auto shown = text_style::shownText (translation);
    const bool fits = text_style::stop_reason::completeHeight (shown, font, room.getWidth()) <= room.getHeight()
        || text_style::stop_reason::tightRows (shown, font, room.getWidth()).height() <= room.getHeight();
    if (! fits)
        std::cerr << "SIGNAL reason needs " << text_style::stop_reason::completeHeight (shown, font, room.getWidth())
                  << " px in " << room.getWidth() << "x" << room.getHeight() << ": " << translation << '\n';
    return fits;
}
// The four long SIGNAL reasons are judged in their pane instead of the one-line slot.
// 復帰の知らせと Guide の知らせ。期待する文をここに持たず、行数と幅だけを照らす。
inline bool judgedByLinesOnly (const juce::String& english)
{
    return footer_notice_font::isRecoveryNotice (english) || footer_notice_font::oneStepRecoveryNotice (english)
        || english.containsChar ('\n') || english.startsWith ("No Guide received")
        || english.startsWith ("Nothing to stop here now.");
}
inline bool judgedInItsPane (const juce::String& english, const juce::String& translation, bool& fits)
{
    // FREQ の menu の見出し（HyphaDisplaySettings.h）。menu の幅は字に合わせて広がる。
    if (english == "RANGE" || english == "TILT" || english == "SMOOTH" || english == "LIGHT"
        || english == "FALL" || english == "FILL" || english == "MATCH SPAN")
        return true;
    if (english == "DELAY UNREAD RETRY" || english == "DELAY UNSTABLE RETRY")
    {
        const auto compactJa = juce::String::fromUTF8 (english == "DELAY UNREAD RETRY"
            ? u8"遅延未測定。間の処理を確認し、停止したまま再測定" : u8"遅延が不安定。間の処理を確認し、停止したまま再測定");
        const auto key = measure_face::compactDelayTerminal (english.toStdString());
        fits = ! key.empty() && signalReasonFitsItsPane (compactJa) && fits;
        return true;
    }
    if (english != "PARTIAL FINAL NEAR ZERO" && english != "PINK LOW COHERENCE"
        && english != "NO GAIN CHANGE" && english != "NO SINGLE DELAY" && english != "DELAY BY FREQUENCY")
        return false;
    jassert (! measure_face::signalTerminalTranslationKey (english.toStdString()).empty());
    fits = signalReasonFitsItsPane (translation) && fits;
    return true;
}
}
