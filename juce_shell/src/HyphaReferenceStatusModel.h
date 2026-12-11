#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaReferenceGuide.h"
#include "reference_audition/ReferenceRuntimeV2Model.h"

// 状態の帯。今の役の状態を 3 つに分ける：聴ける（水色）／準備中（金、何を待って
// いるか・進めるために何をするか）／できない（灰、理由と直し方）。無言にしない（R-28）。色で採点しない。
namespace hypha::reference_ui
{
struct State;

enum class StatusKind { ready, waiting, unable };
enum class PlaybackWait { unknown, dawStopped, postNotReporting, postBypassed };

inline PlaybackWait playbackWaitFor (bool callbackLive, bool positionValid, bool playing, int signalCode) noexcept
{
    if (signalCode == 2) return PlaybackWait::postBypassed; // stable signal-state C ABI
    if (! callbackLive) return PlaybackWait::postNotReporting;
    return positionValid && ! playing ? PlaybackWait::dawStopped : PlaybackWait::unknown;
}

inline bool versionBlindHostStopped (bool active, bool explicitHostStop) noexcept
{
    return active && explicitHostStop;
}

inline const char* playbackWaitText (PlaybackWait wait) noexcept
{
    switch (wait)
    {
        case PlaybackWait::postBypassed: return "POST BYPASSED / ENABLE POST";
        case PlaybackWait::postNotReporting: return "WAITING FOR POST / CHECK PLAYBACK";
        case PlaybackWait::dawStopped: return "DAW STOPPED / PLAY DAW";
        case PlaybackWait::unknown: break;
    }
    return "";
}

struct StatusLine
{
    StatusKind kind = StatusKind::waiting;
    juce::String text;
    bool startsWithBPositionWait = false;
};

// 段階が「聴ける」「準備中（待てば進む・DAW の再生で進む）」「できない（利用者か Kirin OS の操作が要る）」の
// どれか。全ての段階がどれか 1 つに入る（テストで固定する）。
StatusKind kindOf (SourceStep) noexcept;
// returnInFooter：A を下げた量を足元の RETURN（+x dB）が出している（300% 以上）。状態の文ではもう言わない。
// Presentation only: preserve the selection during ordinary page loading.
bool versionAuditionHeard (const State&) noexcept;
bool versionSourceShowsLiveA (const State&) noexcept;
StatusLine referenceStatusLine (const State&, bool returnInFooter = false);
// 鳴っていた役を Kirin OS の公開が変えた（1）・外した（2）ので A へ戻したことを言う行（「B: KIRIN OS CHANGED THE SECTION / ...」）。
juce::String publicationReturnLine (int change, int slot, const juce::String& waiting = {});
// Kirin OS の準備の状態（まだ聴けない曲）の言い方。B の一覧の短い語と、状態の行の「理由 / 直し方」。
// 聴ける曲・Kirin OS から届いていない曲は空。確かめられない曲（preparationFailed）は「できない」。
juce::String preparationWord (const reference_audition::RuntimeSongPreparation&);
juce::String preparationLine (const reference_audition::RuntimeSongPreparation&);
bool preparationFailed (const reference_audition::RuntimeSongPreparation&) noexcept;
// 鳴っている役の gain の読み（「V +1.5 dB」。承認して A を下げているなら、その量を足した後の gain）。追従・固定・
// 元の音量は状態の文が言うので添えない。合わせられないときだけ MATCH UNAVAILABLE を添える。
juce::String gainReadout (const State&);
juce::Colour statusColour (StatusKind) noexcept;
void paintStatusDot (juce::Graphics&, juce::Rectangle<int> line, StatusKind);
}
