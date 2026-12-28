#pragma once

#include "HyphaAppNeedsTwoMix.h"
#include "HyphaLanguage.h"
#include "HyphaTextButton.h"
#include "HyphaAppRailTypography.h"
#include "app_compare/PostAppInPlaceMatch.h"
#include "app_compare/AppMatchStatusCopy.h"
#include "HyphaReferenceAppEnded.h"

// APP の最初の選択（中央の「アプリを選ぶ」）と、押せない項目の理由（何が足りず、何で押せるか）。判定だけで、
// 新しい動きは作らない（押すのは APP か比較メニューの「別のアプリを選ぶ」と同じ）。
namespace hypha::reference_ui
{
// 「アプリを選んでください」「APP を押してください」を出している画面。
inline bool offersFirstAppChoice (const app_compare::PostAppSnapshot& state, app_compare::DawPlaybackView dawPlayback,
                                  bool returning) noexcept
{
    using Phase = app_compare::PostAppSnapshot::Phase;
    using Reason = app_compare::PostHelperLifecycle::Reason;
    if (! state.twoMix || returning || app_compare::activeReturnDisplayKey (state, dawPlayback) != nullptr
        || app_compare::replacementFailureKey (state.replacementFailure) != nullptr
        || app_compare::returnPhaseDisplayKey (state) != nullptr)
        return false;
    if (state.phase == Phase::idle)
        return ! state.awaitingAOutput && (state.reason == Reason::none || state.reason == Reason::returned
                                           || state.reason == Reason::stopped);
    return state.phase == Phase::opening || state.phase == Phase::choosing
        || ((state.phase == Phase::matching || state.phase == Phase::listening) && state.selectedPid <= 1);
}

inline juce::Rectangle<int> firstAppChoiceBounds (juce::Rectangle<int> area, int width)
{
    const bool large = width >= 720, wide = width >= 520;
    const int heading = large ? 32 : wide ? 23 : width >= 360 ? 17 : 15;
    area.removeFromTop (app_rail::pickerPromptHeight (area.getHeight(), heading));
    const int height = juce::jmin (large ? 64 : wide ? 52 : 36, area.getHeight() - 4);
    if (height < 28) return {};
    return area.withSizeKeepingCentre (juce::jmin (area.getWidth() - 8, large ? 360 : wide ? 280 : 200), height);
}

// 比較メニューの「音量を合わせる」が押せない理由（押せるときは空）。
inline const char* appMatchRefusal (const app_compare::PostAppSnapshot& state, app_compare::DawPlaybackView dawPlayback) noexcept
{
    using Phase = app_compare::PostAppSnapshot::Phase;
    if (app_compare::offersInPlaceMatch (state)) return "";
    if (! state.twoMix) return appNeedsTwoMixReason;
    if (state.selectedPid <= 1) return "Choose an app first.";
    if (app_compare::showsAppReturnPending (state)) return "Wait for normal DAW output, then press APP.";
    if (state.phase == Phase::ready) return "Press APP to start comparing first.";
    if (state.rematchWaitsForDaw) return app_compare::rematchWaitKey (dawPlayback);
    // 合わせ終わった後に押せないのは、offersInPlaceMatch() に足りない物だけ：DAW が動いているのに App の音が無い。
    if (state.matchPercent >= 100 && ! state.matchPaused && ! app_compare::showingRematch (state) && state.hostLive && ! (state.appFrameReceived && state.appSignal)
        && (state.phase == Phase::matching || state.phase == Phase::listening))
        return app_compare::matchAskKey (app_compare::MatchAsk::app, false);
    // 待ちの行・DAW の釦と同じ判定（matchAsk）で、どちらを鳴らすかを言う。
    const auto ask = app_compare::matchAsk (state, dawPlayback);
    if (state.matchPaused) return app_compare::pausedMenuKey (ask);
    if (const auto* play = app_compare::matchAskKey (ask, state.matchPercent < 100 || app_compare::showingRematch (state))) return play;
    return app_compare::matchRunningKey (state);
}

inline const char* appChooseRefusal (const app_compare::PostAppSnapshot& state) noexcept
{
    return ! state.twoMix ? appNeedsTwoMixReason
         : app_compare::showsAppReturnPending (state) ? "Wait for normal DAW output, then press APP." : "";
}

// 押せない項目のすぐ下に理由を 1 行足す（項目そのものは変えない）。
inline juce::PopupMenu withRefusals (const juce::PopupMenu& source, const app_compare::PostAppSnapshot& state,
                                     app_compare::DawPlaybackView dawPlayback, const juce::String& app)
{
    juce::PopupMenu result;
    for (juce::PopupMenu::MenuItemIterator item (source); item.next();)
    {
        const auto& row = item.getItem();
        result.addItem (row);
        const juce::String reason (row.isEnabled ? "" : row.itemID == 4 ? appMatchRefusal (state, dawPlayback)
                                   : row.itemID == 1 ? appChooseRefusal (state) : "");
        if (reason.isNotEmpty()) // %1 is the APP button's own name, as the page says it
            result.addItem (-1, hypha::i18n::tr (reason).replace ("%1", app.isNotEmpty() ? app : "APP"), false, false);
    }
    return result;
}

inline const char* compareMenuRefusal (const app_compare::PostAppSnapshot& state) noexcept
{
    if (! state.twoMix) return appNeedsTwoMixReason;
    return state.phase == app_compare::PostAppSnapshot::Phase::recovering
        ? "Wait until the comparison has ended." : "Press APP to choose an app first.";
}
}
