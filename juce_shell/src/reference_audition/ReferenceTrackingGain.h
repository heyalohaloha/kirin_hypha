#pragma once

#include "ReferenceLiveWindowLoudness.h"
#include "ReferenceRuntimeV2Measurement.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace hypha::reference_audition
{
struct VisualBinding;

// B・V の追従 gain。live PRE/POST 比較の AUTO（INV-LC16）と同じ値で動かす：1 秒ごとに測り直し、
// 0.5 dB 以内は動かさず、動かすときは Audio Thread で 50 ms の直線の ramp。上限（True Peak）を超える
// gain は上限まで上げて追従を続け、届かない量を言う。利用者の MATCH の gain から ±6 dB を超える gain には
// 動かさず、範囲の端で追従を続け、残る差を言う。ceiling は幅より優先し、必要なら下限より下げる。
// 動かすのは参照の試聴コピーだけで、A は動かさない。C は Match の後に固定で、追従しない。
inline constexpr double trackingIntervalSeconds = 1.0;
inline constexpr double trackingToleranceDb = 0.5;
inline constexpr double trackingRampSeconds = 0.05;
inline constexpr double trackingRangeDb = 6.0;

enum class TrackingAction : std::uint8_t
{
    keep,        // 0.5 dB 以内、または測れていない（窓が足りない・無音）。今の gain を保つ
    move         // gainDb へ動かす（上限でも追従は続く）
};

// C の MATCH をもう一度（鳴っている C の gain を今の A の窓で決め直して固定する）の結果。
enum class RematchResult : std::uint8_t
{
    matched,           // 決め直した（gain は 50 ms の ramp で動く）
    notPlaying,        // C が鳴っていない（押すと C を鳴らす。選ぶときに合わせる）
    original,          // Kirin OS で「元の音量」にした Check（合わせない）
    peakMatch,         // True Peak で合わせる Check（選ぶときに合わせる。A を押してから C でやり直す）
    levelUnavailable,  // A の窓（Cue と同じ長さ）が足りない
    sourceLevelUnavailable  // C 側の確定音量または上げるためのピークが無い
};

struct TrackingStep
{
    TrackingAction action = TrackingAction::keep;
    double gainDb = 0.0;
    double shortfallDb = 0.0;  // ピーク上限で届かない量
    double rangeShortfallDb = 0.0; // 幅の端で残る差（正：A より小さい、負：A より大きい）
};

// 選ぶときと同じ上限：gain を掛けた参照の peak は max(−1 dBTP, A の max TP, 参照の max TP) を超えない。
// 上げられる幅（0 以上）を返す。参照の peak が分からなければ 0（上げない）。
double referenceGainHeadroomDb (double sourcePeakDbtp, double aPeakDbtp, bool converted = false) noexcept;

// 2026-10-03：上限を超える MATCH は上限まで上げて鳴らし、利用者が承認すれば A（POST の出力全体）を下げて合わせる。
// heldAttenuationDb は承認して下げている量（0 以下）。参照の gain は今までどおり「A − 参照の値」で、出力では
// 下げた量が足される。上限は下げた後の音で見る：参照の peak ＋ gain ＋ 下げた量が max(−1 dBTP, 下げた A の
// max TP, 参照の max TP) を超えるなら超える。
bool referenceGainExceedsCeiling (double requiredGainDb, double sourcePeakDbtp, double aPeakDbtp,
                                  double heldAttenuationDb = 0.0, bool converted = false) noexcept;
// 超えるときに申し出る下げ幅（0 以下）：差の全部（参照は元の音量のまま、A を差だけ下げる。live 比較・
// ローカル Blind と同じ）。上げなくてよい（requiredGainDb が 0 以下）なら 0。
double referenceAttenuationToMatch (double requiredGainDb) noexcept;

// 2026-11-04（押した役を止めない）：上限で届かないときも上限まで上げて鳴らし、足りない量を状態の行で言う。
// 0.5 dB（聞いて分からない差）を超えるときは、A を下げて合わせるボタンを状態の行に足す。押したときの MATCH・
// 追従・C の MATCH のやり直しで同じ。
inline constexpr double peakShortfallToleranceDb = 0.5;
// requiredGainDb を掛けると上限をどれだけ超えるか（0 以上。超えなければ 0）。heldAttenuationDb は承認して下げている量。
double referencePeakShortfallDb (double requiredGainDb, double sourcePeakDbtp, double aPeakDbtp,
                                 double heldAttenuationDb = 0.0, bool converted = false) noexcept;

// 1 回の追従。requiredGainDb は今の窓から求めた gain、currentGainDb は掛けている gain、anchorGainDb は
// 利用者の MATCH の gain（NaN なら幅を見ない）。値が無い（NaN）・±100 dB を超えるときは動かさない。
// heldAttenuationDb は承認して A を下げている量（上限は下げた後の音で見る）。
TrackingStep trackingStep (double requiredGainDb, double currentGainDb, double sourcePeakDbtp, double aPeakDbtp,
                           double anchorGainDb = std::numeric_limits<double>::quiet_NaN(),
                           double heldAttenuationDb = 0.0, bool converted = false) noexcept;

// Audio Thread のみ。gain を rampFrames の直線で目標へ動かす。各フレームを ramp の始点からの直線上に
// 置くので丸めが積もらない。聴こえていないあいだは settle で即座に合わせる（誰にも聴こえない）。
class TrackingGainRamp
{
public:
    float next (float wanted, int rampFrames) noexcept
    {
        if (!std::isfinite(wanted) || wanted < 0.0f) wanted = target;
        if (wanted != target)
        {
            start = current;
            target = wanted;
            position = 0;
            frames = std::max (1, rampFrames);
        }
        if (position < frames)
        {
            ++position;
            current = position >= frames
                ? target
                : start + (target - start) * (static_cast<float> (position) / static_cast<float> (frames));
        }
        return current;
    }

    void settle (float wanted) noexcept
    {
        if (!std::isfinite(wanted) || wanted < 0.0f) return;
        start = current = target = wanted;
        position = frames;
    }

    float value() const noexcept { return current; }
    bool constantFor (float wanted, int /*rampFrames*/) const noexcept
    { return current == wanted && target == wanted && position >= frames; }

private:
    float start = 1.0f, current = 1.0f, target = 1.0f;
    int position = 1, frames = 1;
};

// V：A の直近の点と、位置合わせで対応する V の位置の Kirin OS の LUFS-M（100 ms ごと、添字 i は
// (i+1)·hop で終わる 400 ms）を対にして、両方をそれぞれゲートつきで積算する。差が V の gain。
// 対応が分からない点（DAW の位置が不明・V の外・V の値が無い）は使わない。
struct PairedWindowLoudness
{
    LiveWindowLoudness a, reference;
    int pairs = 0;
};

PairedWindowLoudness pairedWindowLoudness (const std::vector<KirinMeterHistoryEntry>& history,
                                           const VisualBinding& binding,
                                           int windowBlocks = liveWindowBlocks);
}
