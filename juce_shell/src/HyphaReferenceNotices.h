#pragma once

#include "HyphaDisplayNumber.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferencePendingUI.h"
#include "HyphaReferenceRuntimeView.h"

#include <algorithm>

// 2026-10-06：値を入れて組み立てる Reference の文（足元に一度出す知らせと、A を下げる承認の申し出）。editor はここで
// 作った文だけを出し、試験は同じ関数で全部の組み合わせを作って、日本語の画面に英語が残らないかを確かめる。
namespace hypha::reference_ui::notice
{
// 押した役がまだ鳴らせない理由：MATCH の失敗があればそれ、無ければその役の段階（「V: Preparing」）。
inline juce::String roleUnavailable (int slot, SourceStep step, reference_audition::MatchFailure failure,
                                     const juce::String& rejectionCode = {})
{
    const juce::String letter (roleLetter (slot));
    if (step == SourceStep::sourceReadBlocked) return letter + ": " + stepText (step); // before an older MATCH failure
    if (const auto text = runtime_view::matchFailureText (failure); text.isNotEmpty()) return text;
    if (slot == 1 && rejectionCode == "reference_reattach_choose_source")
        return letter + ": " + stepText (SourceStep::reattachChooseSource);
    if (step == SourceStep::attention && rejectionCode.isNotEmpty())  // 文の無い理由はコードで言う（2026-10-18）
        return letter + ": " + juce::String ("Not usable in Hypha (%1)").replace ("%1", rejectionCode);
    return step == SourceStep::ready ? letter + " could not switch at this playhead. A remains live; retry when " + letter + " is ready."
                                     : letter + ": " + stepText (step);
}

// A press that had been waiting was answered with its own reason; the role may be ready again by now.
inline juce::String answeredPress (const reference_audition::PendingAuditionView& answer, int slot, const juce::String& otherwise)
{
    if (answer.slot != slot || answer.waiting()) return otherwise;
    const auto letter = juce::String (roleLetter (slot)) + ": ";
    if (answer.reasonCode == reference_audition::sourceReadBlocked) return letter + stepText (SourceStep::sourceReadBlocked);
    if (answer.reasonCode == reference_audition::sourceReadInterrupted)
        return letter + "macOS blocked the file for a moment. Press " + juce::String (roleLetter (slot)) + " again.";
    return answer.reasonCode == "reference_selection_changed"
        ? letter + "the song changed while the press waited. Press " + juce::String (roleLetter (slot)) + " again." : otherwise;
}
inline juce::String answeredPress (const reference_audition::Snapshot& state, int slot, const juce::String& otherwise)
{
    const auto aside = state.refusedAside.slot == slot ? refusedAsideText (state.refusedAside) : juce::String();
    return aside.isNotEmpty() ? aside : answeredPress (state.pendingAudition, slot, otherwise);
}

// BLIND が始まらなかった訳。macOS に断られた時はその理由、ほかは今までの文。
inline juce::String blindNotStarted (const reference_audition::Snapshot& state)
{
    for (const auto* answer : { &state.refusedAside, &state.pendingAudition })
        if (answer->blind && ! answer->waiting())
            if (const auto why = refusedAsideText (*answer); why.isNotEmpty()) return why;
    return "Blind not started. Check both sources";
}

// 申し出のボタンの文。足りない量は状態の行が言う。
inline juce::String lowerAOfferAction (double neededAttenuationDb)
{
    return "LOWER A " + hypha::display_number::fixedAscii (-neededAttenuationDb, 1) + " dB";
}

// Kirin OS の項目を外した：最初の名前と数、なぜ（名前の字）と直し方（Kirin OS で名前を直す。ほかは準備し直す）。
inline juce::String librarySkipped (const std::vector<reference_audition::RuntimeSkippedItem>& items)
{
    if (items.empty()) return {};
    const auto named = std::find_if (items.begin(), items.end(), [] (const auto& item) { return item.name.isNotEmpty(); });
    const bool names = std::all_of (items.begin(), items.end(), [] (const auto& item) { return item.nameUnreadable; });
    const auto count = static_cast<int> (items.size());
    if (named == items.end())
        return count == 1 ? juce::String ("A Kirin OS item was not read. Prepare it again in Kirin OS.")
                          : juce::String (count) + " Kirin OS items were not read. Prepare them again in Kirin OS.";
    const auto name = "\"" + named->name + "\"";
    if (count == 1)
        return names ? name + ": name not readable. Rename it in Kirin OS." : name + " was not read. Prepare it again in Kirin OS.";
    const auto more = juce::String (count - 1);
    return names ? name + " and " + more + " more: names not readable. Rename them in Kirin OS."
                 : name + " and " + more + " more were not read. Prepare them again in Kirin OS.";
}

}
