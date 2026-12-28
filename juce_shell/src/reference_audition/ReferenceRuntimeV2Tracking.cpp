#include "ReferenceRuntimeV2Controller.h"
#include "ReferencePeakCeiling.h"

#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
namespace
{
constexpr double unavailable = std::numeric_limits<double>::quiet_NaN();

double louder (double first, double second) noexcept
{
    return ! std::isfinite (first) ? second : ! std::isfinite (second) ? first : std::max (first, second);
}
}

int RuntimeV2Controller::matchWindowBlocks() const
{
    return matchWindowBlocksFor (followA.load (std::memory_order_acquire));
}

int RuntimeV2Controller::matchWindowBlocksFor (bool follow) const
{
    // FOLLOW A（B・C）は曲全体に合わせるので、A は ALL の窓（直近 10 分まで）で測る。
    if (! versionComparison && follow) return aWindowMaximumBlocks;
    if (trackingEnabled.load (std::memory_order_acquire)) return liveWindowBlocks;
    const juce::ScopedLock lock (stateLock);
    return currentSnapshot.cueWindowBlocks;
}

// 選んでいるあいだ 1 秒ごとに、A の直近の窓から gain を求め直す（メッセージスレッド）。
// B は「A の直近 10 秒 − 鳴らしている Cue の値（無ければ曲全体）」、V は「A の直近 10 秒 − 位置合わせで
// 対応する V の同じ内容」。窓が足りない（再生直後・シークの後・無音）ときは今の gain を保つ。
// ceiling・MATCH の幅で届かないあいだも追従を続け、範囲へ戻れば同じ選択のまま合わせる。
TrackingAction RuntimeV2Controller::followSelection (const std::vector<KirinMeterHistoryEntry>& history,
                                                     double aSessionPeakDbtp) noexcept
{
    if (! trackingAudible() || ! ready.load (std::memory_order_acquire)) return TrackingAction::keep;
    const auto generation = normalSelectionGeneration.load (std::memory_order_acquire);
    std::shared_ptr<const RuntimeSource> source;
    juce::String mode;
    double currentGain = 0.0, anchorGain = unavailable, selectionAPeak = unavailable, cueLoudness = unavailable, cuePeak = unavailable, loudnessOffset = 0.0;
    bool cueLevel = false;
    double hostRate=0.0;
    {
        const juce::ScopedLock lock (stateLock);
        if (currentSnapshot.tracking != TrackingState::following) return TrackingAction::keep;
        source = publishedSource;
        hostRate=requestedConfiguration.sampleRate;
        mode = currentSnapshot.comparisonMode;
        currentGain = currentSnapshot.appliedGainDb;
        anchorGain = trackingAnchorDb;
        selectionAPeak = currentSnapshot.aMaximumTruePeakDbtp;
        cueLevel = currentSnapshot.cueLevelAvailable && ! versionComparison;
        cueLoudness = currentSnapshot.cueIntegratedLoudness;
        cuePeak = currentSnapshot.cueMaximumTruePeakDbtp;
        loudnessOffset = currentSnapshot.sourceLoudnessOffsetLu;
    }
    if (source == nullptr) return TrackingAction::keep;
    const auto& summary = source->measurementSummary;
    const auto sourceLoudness = loudnessOffset + (cueLevel ? cueLoudness
        : summary && summary->loudnessLufsI ? *summary->loudnessLufsI : unavailable);
    const auto sourcePeak = cueLevel && std::isfinite (cuePeak) ? cuePeak
        : summary && summary->maximumTruePeakDbtp ? *summary->maximumTruePeakDbtp : unavailable;
    double aLoudness = unavailable, required = unavailable;
    if (versionComparison)
    {
        const auto paired = pairedWindowLoudness (history, visualBinding());
        if (paired.a.gatedBlocks < liveWindowMinimumGatedBlocks
            || paired.reference.gatedBlocks < liveWindowMinimumGatedBlocks)
            return TrackingAction::keep;
        required = paired.a.lufs - (paired.reference.lufs + loudnessOffset);
    }
    else
    {
        if (mode != "loudness_match") return TrackingAction::keep;
        const auto window = liveWindowLoudness (history);
        if (window.gatedBlocks < liveWindowMinimumGatedBlocks) return TrackingAction::keep;
        aLoudness = window.lufs;
        required = aLoudness - sourceLoudness;
    }
    const auto step = trackingStep (required, currentGain, sourcePeak, louder (aSessionPeakDbtp, selectionAPeak), anchorGain,
                                    heldAttenuationDb.load (std::memory_order_acquire),
                                    referenceRateConverted(double(source->audio.sampleRateHz),hostRate));
    if (step.action == TrackingAction::keep)
    {
        const juce::ScopedLock lock (stateLock);
        if (std::isfinite (required) && normalSelectionGeneration.load (std::memory_order_acquire) == generation
            && bSelected.load (std::memory_order_acquire) && currentSnapshot.tracking == TrackingState::following)
        {
            currentSnapshot.rangeShortfallDb = step.rangeShortfallDb;
            noteShortfallLocked (step.shortfallDb, required);
            holdCurrentGainLocked();
        }
        return TrackingAction::keep;
    }

    const juce::ScopedLock lock (stateLock);
    if (normalSelectionGeneration.load (std::memory_order_acquire) != generation
        || ! bSelected.load (std::memory_order_acquire) || currentSnapshot.tracking != TrackingState::following)
        return TrackingAction::keep;
    currentSnapshot.rangeShortfallDb = step.rangeShortfallDb;
    noteShortfallLocked (step.shortfallDb, required);  // 先に書く：戻す控え（applyMatchedGainLocked）にも同じ量が入る
    applyMatchedGainLocked (step.gainDb, versionComparison ? currentSnapshot.aIntegratedLoudness : aLoudness,
                            louder (aSessionPeakDbtp, selectionAPeak), sourceLoudness, sourcePeak);
    return TrackingAction::move;
}

void RuntimeV2Controller::applyMatchedGainLocked (double gainDb, double aLoudness, double aPeakDbtp,
                                                  double sourceLoudness, double sourcePeakDbtp) noexcept
{
    bLinearGain.store (static_cast<float> (std::pow (10.0, gainDb / 20.0)), std::memory_order_release);
    auto& state = currentSnapshot;
    state.appliedGainDb = gainDb;
    state.aIntegratedLoudness = aLoudness;
    state.aMaximumTruePeakDbtp = aPeakDbtp;
    state.adjustedBIntegratedLoudness = std::isfinite (sourceLoudness) ? sourceLoudness + gainDb : unavailable;
    state.adjustedBMaximumTruePeakDbtp = std::isfinite (sourcePeakDbtp) ? sourcePeakDbtp + gainDb : unavailable;
    state.loudnessDeltaBMinusA = std::isfinite (state.aIntegratedLoudness) && std::isfinite (state.adjustedBIntegratedLoudness)
        ? state.adjustedBIntegratedLoudness - state.aIntegratedLoudness : unavailable;
    state.truePeakDeltaBMinusA = std::isfinite (state.aMaximumTruePeakDbtp) && std::isfinite (state.adjustedBMaximumTruePeakDbtp)
        ? state.adjustedBMaximumTruePeakDbtp - state.aMaximumTruePeakDbtp : unavailable;
    holdCurrentGainLocked();
}

// V の自動特定。Version の指紋は作業スレッドが ranges から読んでおき（library が変わったとき・読めなかった
// ものを読み直すとき）、ここでは A の直近と照合するだけ（メッセージスレッドでファイルを読まない）。
VersionIdentity RuntimeV2Controller::identifyVersions (const KirinFingerprint& slice, std::int64_t endTick)
{
    if (! versionComparison) return {};
    return versionIdentifier.identify (slice, endTick);
}

// C の MATCH をもう一度（C の画面の右上の MATCH）。鳴っている C の gain を
// 「A の直近（Cue と同じ長さ）− Cue の Kirin OS の値（無ければ曲全体）」に決め直して固定する。追従は
// しない。上限（True Peak）を超えるなら今の gain を保って理由を返す（R-28）。A は動かさない。
RematchResult RuntimeV2Controller::rematch (double aLoudness, double aSessionPeakDbtp) noexcept
{
    if (versionComparison || trackingEnabled.load (std::memory_order_acquire)
        || ! ready.load (std::memory_order_acquire) || ! bSelected.load (std::memory_order_acquire))
        return RematchResult::notPlaying;
    const auto generation = normalSelectionGeneration.load (std::memory_order_acquire);
    std::shared_ptr<const RuntimeSource> source;
    double selectionAPeak = unavailable, cueLoudness = unavailable, cuePeak = unavailable, loudnessOffset = 0.0;
    bool cueLevel = false;
    double hostRate=0.0;
    {
        const juce::ScopedLock lock (stateLock);
        if (currentSnapshot.comparisonMode == "peak_match") return RematchResult::peakMatch;
        if (currentSnapshot.tracking == TrackingState::none || currentSnapshot.comparisonMode != "loudness_match")
            return RematchResult::original;
        source = publishedSource;
        hostRate=requestedConfiguration.sampleRate;
        selectionAPeak = currentSnapshot.aMaximumTruePeakDbtp;
        cueLevel = currentSnapshot.cueLevelAvailable && ! followA.load (std::memory_order_acquire);  // FOLLOW A は曲全体
        cueLoudness = currentSnapshot.cueIntegratedLoudness;
        cuePeak = currentSnapshot.cueMaximumTruePeakDbtp;
        loudnessOffset = currentSnapshot.sourceLoudnessOffsetLu;
    }
    if (source == nullptr) return RematchResult::notPlaying;
    const auto& summary = source->measurementSummary;
    const auto sourceLoudness = loudnessOffset + (cueLevel ? cueLoudness
        : summary && summary->loudnessLufsI ? *summary->loudnessLufsI : unavailable);
    const auto sourcePeak = cueLevel && std::isfinite (cuePeak) ? cuePeak
        : summary && summary->maximumTruePeakDbtp ? *summary->maximumTruePeakDbtp : unavailable;
    if (! std::isfinite (sourceLoudness)) return RematchResult::sourceLevelUnavailable;
    if (! std::isfinite (aLoudness)) return RematchResult::levelUnavailable;
    const auto required = aLoudness - sourceLoudness;
    const auto held = heldAttenuationDb.load (std::memory_order_acquire);
    if (! std::isfinite (required) || required < -100.0 || required > 100.0
        || (required + held > 0.0 && ! std::isfinite (sourcePeak)))
        return RematchResult::sourceLevelUnavailable;
    const auto aPeak = louder (aSessionPeakDbtp, selectionAPeak);
    const auto shortfall = referencePeakShortfallDb (required, sourcePeak, aPeak, held,
        referenceRateConverted(double(source->audio.sampleRateHz),hostRate));

    const juce::ScopedLock lock (stateLock);
    if (normalSelectionGeneration.load (std::memory_order_acquire) != generation || ! bSelected.load (std::memory_order_acquire))
        return RematchResult::notPlaying;
    beginMatchLocked();  // 成功は前の失敗と承認の下げ幅を必ず消す
    currentSnapshot.tracking = TrackingState::fixed;
    noteShortfallLocked (shortfall, required);  // 先に書く：戻す控えにも同じ量が入る
    applyMatchedGainLocked (required - shortfall, aLoudness, aPeak, sourceLoudness, sourcePeak);  // 届かなければ上限まで
    trackingAnchorDb = required - shortfall;
    if (heldSelection.valid) heldSelection.facts.anchorGainDb = required - shortfall;
    return RematchResult::matched;
}

// 流し方を替える時の鳴っている B・C（メッセージスレッド）：新しい流し方の決まりで MATCH を決める。FOLLOW A は曲全体の値と
// A の ALL の窓、LOOP は今までどおり（B は Cue と A の直近 10 秒で追従、C は Cue で固定）。上限・Peak で届かない量・
// A を下げる申し出は押した時と同じ道（matchedSelection）。元の音量（合わせない役）は gain を変えない。
RuntimeV2Controller::ModeMatch RuntimeV2Controller::matchForMode (bool follow, double aLoudness, double aSessionPeakDbtp,
                                                                 PreparedNormalSelection& prepared) const noexcept
{
    std::shared_ptr<const RuntimeSource> source;
    juce::String mode;
    double selectionAPeak = unavailable, cueLoudness = unavailable, cuePeak = unavailable, loudnessOffset = 0.0;
    bool cueLevel = false;
    {
        const juce::ScopedLock lock (stateLock);
        mode = currentSnapshot.comparisonMode;
        if (currentSnapshot.tracking == TrackingState::none || mode == "original") return ModeMatch::unchanged;
        source = publishedSource;
        selectionAPeak = currentSnapshot.aMaximumTruePeakDbtp;
        cueLevel = currentSnapshot.cueLevelAvailable;
        cueLoudness = currentSnapshot.cueIntegratedLoudness;
        cuePeak = currentSnapshot.cueMaximumTruePeakDbtp;
        loudnessOffset = currentSnapshot.sourceLoudnessOffsetLu;
    }
    if (source == nullptr) return ModeMatch::failed;
    const auto levels = matchLevelsFor (follow, *source, cueLevel, cueLoudness, cuePeak, loudnessOffset);
    const auto aPeak = louder (aSessionPeakDbtp, selectionAPeak);
    double required = 0.0;
    auto failure = requiredMatchGain (mode, levels, aLoudness, aPeak, required);
    if (failure != MatchFailure::none || ! matchedSelection (mode, required, levels, aLoudness, aPeak, prepared, failure))
        return ModeMatch::failed;
    prepared.tracking = trackingFor (mode, follow);
    return ModeMatch::matched;
}
}
