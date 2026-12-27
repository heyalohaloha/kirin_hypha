#pragma once
#include "reference_audition/ReferenceAuditionController.h"
#include "reference_audition/ReferenceTrackingGain.h"

// C の MATCH（2026-10-31）：A の直近が Cue の長さ（最長 30 秒）に足りないあいだに押された MATCH は断らずに
// 待たせ、たまり次第合わせる（押した C の MATCH を捨てない）。C を止めた・
// 替えた・元の音量の C は待ちを捨てる。
namespace hypha::reference_ui
{
enum class RematchWait : std::uint8_t { done, wait, drop };

constexpr RematchWait rematchWait (reference_audition::RematchResult result) noexcept
{
    using R = reference_audition::RematchResult;
    switch (result)
    {
        case R::matched:          return RematchWait::done;
        case R::levelUnavailable: return RematchWait::wait;
        case R::notPlaying:
        case R::original:
        case R::sourceLevelUnavailable:
        case R::peakMatch:        return RematchWait::drop;
    }
    return RematchWait::drop;
}

// The C a waiting MATCH belongs to: the C that sounds, its Check and Cue, and C's own selection
// generation. Showing B or V while C sounds keeps the press; another C selection drops it.
inline juce::String rematchTarget (const reference_audition::Snapshot& latest)
{
    if (latest.audibleComparisonSlot != 2) return {};
    const auto& check = latest.checkSelection ? *latest.checkSelection : latest;
    return check.checkId + "|" + check.cueId + "|" + juce::String ((juce::int64) check.selectionGeneration)
         + (latest.followA ? "|follow" : "");  // 流し方を替えたら待たせた合わせ直しを捨てる
}

// C を押した後も待たせた MATCH を続けるか：鳴り続けている同じ C を押し直しただけなら、合わせ直しは始まらないので
// 待ちを残す（消すと仮の gain のままになる）。C が鳴っていない・別の C・流し方が替わった時は捨てる。
inline double rematchAfterPress (double waitingSince, const juce::String& waitsFor, const juce::String& soundsNow)
{
    return waitingSince > 0.0 && soundsNow.isNotEmpty() && soundsNow == waitsFor ? waitingSince : 0.0;
}
}
