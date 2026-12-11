#pragma once
#include <cmath>
#include "ReferenceKirinSpectrum.h"
#include "ReferenceASong.h"
#include "ReferenceLiveWindowLoudness.h"
#include "ReferenceKirinFingerprint.h"
#include <limits>
#include "ReferenceRuntimeV2Measurement.h"
#include "kirin_hypha_reference_visual_ffi.h"
namespace hypha::reference_audition
{
struct ReferenceWatchMeterReceipt;
struct ReferenceWatchBalance;
struct ReferenceWatchVersion;
struct VisualBinding
{
    std::shared_ptr<const RuntimeSource> source;
    std::shared_ptr<const RuntimeDetailedMeasurement> overview;
    juce::String key, presetId, presetRevisionId, checkId, candidateId, cueId;
    std::int64_t hostRate = 0, hostAnchor = 0, sourceAnchor = 0, hostPosition = -1;
    int channels = 0;
    uint32_t boardRole = 0; // controller's actually selected C or V, not the requested board
    std::uint64_t boardMapping = 0;
    bool boardGainQualified = false;
    bool aligned = false, hidden = false, hostPositionValid = false;
    bool mapPosition (std::int64_t host, std::int64_t& output) const noexcept
    {
        constexpr auto limit = std::numeric_limits<std::int64_t>::max() / 4;
        for (const auto value : {host, hostAnchor, sourceAnchor}) if (value < -limit || value > limit) return false;
        output = host - hostAnchor + sourceAnchor; return true;
    }
    double gainDb = 0.0;
    bool matched = false;
    // Cue の範囲（元の音の rate の sample）。選択と同じく key に入り、替われば A と V の窓を作り直す。
    std::int64_t sourceCueStartSample = 0, sourceCueEndSample = 0;
    int matchWindowBlocks = 100; // その役の A 側の窓（100 ms のブロック数。C は Cue と同じ長さ）
    int cueLengthBlocks = 100;   // その役の Cue の長さ（100 ms のブロック数。MATCH の下限 10 秒を掛けない）
    // 図の A の線の窓（観測スレッドが集計に使う）。見せ方だけなので key に入れず、変えても測ったものは捨てない。
    int aDisplayWindowBlocks = 100;
    bool songWanted = false;     // C の画面の SONG：A を DAW の頭から溜めた値の集計を出す（溜めるのはいつも）
    double cuePlayheadSeconds = std::numeric_limits<double>::quiet_NaN(); // 鳴っている Cue の位置（ループは折り返す）
};
struct VisualPairBin
{
    KirinReferenceVisualBin a {}, b {};
    std::uint64_t pass = 0;
};
struct WatchObservationEnd
{
    std::int64_t sample = -1;
    double observedAtMs = 0;
    bool fresh (double now) const noexcept
    {
        const auto age = now - observedAtMs;
        return sample >= 0 && age >= 0.0 && age < 1500.0;
    }
    void retain (std::int64_t next, double now) noexcept
    {
        if (next < 0) { *this = {}; return; }
        if (sample != next) { sample = next; observedAtMs = now; }
    }
};
struct VisualTimeline
{
    VisualBinding binding;
    std::shared_ptr<const ReferenceWatchMeterReceipt> watchMeters; // immutable worker receipt, never the board handle
    WatchObservationEnd watchAEnd, watchPairTickEnd, watchPairToneEnd;
    std::vector<VisualPairBin> bins;
    std::shared_ptr<const KirinSpectrumWindow> aKirin; // A の直近の窓（Kirin OS の Cue と同じ定義。長さは binding.aDisplayWindowBlocks）
    LiveWindowLoudness aTargetLoudness; // Fresh-filter Integrated of exactly aKirin's ticks.
    double aTargetTruePeak = std::numeric_limits<double>::quiet_NaN(); // Zero-extended TP of exactly aKirin's ticks.
    std::shared_ptr<const ASongSummary> aSong; // C の SONG の A（DAW の位置ごと。binding.songWanted の間だけ集計する）
    // 2026-10-04：範囲の帯。A の直近 10 分までの 100 ms の bin（古い順）。比べる側の hop にまとめ直して使う。
    std::shared_ptr<const std::vector<KirinReferenceVisualBin>> aTicks;
    int aTickChannels = 0;
    // V の画面の範囲の帯：位置合わせで対応した同じ区間の A と V の 100 ms の bin（直近 30 秒、同じフレーム）。
    std::shared_ptr<const std::vector<KirinReferenceVisualBin>> aPairTicks, vPairTicks;
    int pairTickChannels = 0;
    // V の画面の Check のタブ。位置合わせで対応した同じ区間の A と V（直近 30 秒、同じ定義）。
    std::shared_ptr<const KirinSpectrumWindow> aPairKirin, vPairKirin;
    // A の直近 30 秒の Kirin 指紋と、その最後の区切りの位置（曲の頭から 100 ms 単位）。V の自動特定に使う。
    std::shared_ptr<const KirinFingerprint> aFingerprint;
    std::int64_t aFingerprintEndTick = -1;
    std::int64_t hop = 0;
    std::uint64_t pass = 0, revision = 0;
    bool observing = false, pairedObserving = false;
    // 他の役に属さない A の値だけ。位置合わせした区間は役の変更で無効になる。
    bool hasAData() const noexcept
    { return aKirin || aTicks || aSong || aFingerprint; }
    static std::int64_t outputSample (std::int64_t source, std::int64_t sourceRate, std::int64_t hostRate) noexcept
    {
        if (source < 0 || sourceRate < 8000 || sourceRate > 768000 || hostRate < 8000 || hostRate > 768000) return -1;
        const auto whole = source/sourceRate, remainder = source%sourceRate;
        const auto fraction = (remainder*hostRate+sourceRate-1)/sourceRate;
        if (whole > (std::numeric_limits<std::int64_t>::max()-fraction)/hostRate) return -1;
        return whole*hostRate+fraction;
    }
    std::int64_t boundary (size_t index) const noexcept
    {
        if (!binding.source || hop < 1 || index > size_t(std::numeric_limits<std::int64_t>::max()/hop)) return -1;
        return outputSample (std::int64_t(index)*hop, binding.source->audio.sampleRateHz, binding.hostRate);
    }
    double endpoint(size_t i) const noexcept
    { return binding.source ? double(std::min(std::int64_t(i+1)*hop,binding.source->audio.totalSampleFrames))/binding.source->audio.sampleRateHz : 0; }
    double duration() const noexcept
    { return binding.source ? double (binding.source->audio.totalSampleFrames) / binding.source->audio.sampleRateHz : 0.0; }
};
}
