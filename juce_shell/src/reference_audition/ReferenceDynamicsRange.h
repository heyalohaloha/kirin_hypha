#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>
#include <utility>

#include "ReferenceRuntimeV2Measurement.h"
#include "kirin_hypha_reference_visual_ffi.h"

namespace hypha::reference_audition
{
inline bool silentVisualBin (const KirinReferenceVisualBin& bin, int channels) noexcept
{
    if (bin.frames == 0 || channels < 1 || channels > 2) return false;
    for (int channel = 0; channel < channels; ++channel)
        if (std::fpclassify (bin.rms[channel]) != FP_ZERO) return false;
    return true;
}
// 2026-10-04：Dynamics・Loudness・Stereo・Waveform・Transient の Check を、
// A と比べる側（C・V）の区間ごとの値の p10・中央値・p90 で比べる。値は Kirin OS の解析と
// 同じ定義：
//  - 区間（hop）は 100 ms の整数倍。A は VisualMeter の 100 ms の bin を、比べる側の hop にまとめ直して出す。
//  - クレスト：20·log10(sample peak / RMS)。sample peak は区間の両 ch の最大（100 ms の bin の peak の最大）、RMS は全 ch。
//  - LUFS-M・LUFS-S：区間の終わりの値。始めてから 0.4 秒・3 秒までは無い。
//  - 相関：Σlr / √(ΣL²·ΣR²)（−1〜1）。幅：√(S²の平均) / (√(M²の平均) + 1e−10) × 100（150 % まで）。M = (L+R)/2、S = (L−R)/2。
//  - ピーク：区間の sample peak の大きい ch（dBFS）。RMS：全 ch の電力の平均（dBFS）。
//  - 立ち上がり：max(0, RMS − 前の区間の RMS) / RMS（0〜1。Kirin OS の onset_strength_q15 / 32767）。
//  - アタック：ピーク − LUFS-M（同じ区間の上の 2 つ。ピークが音量からどれだけ突き出ているか。2026-10-04 から
//    Transient の Check に使う。Kirin OS の値から作るので、Kirin OS 側に新しい値は要らない）。
// 測れない区間は NaN（無音・mono の相関と幅・始めの LUFS）。
enum class DynamicsFact : std::size_t { crest, lufsM, lufsS, width, correlation, peak, rms, onset, attack, count };

struct DynamicsHops
{
    std::array<std::vector<double>, static_cast<std::size_t> (DynamicsFact::count)> values;
    std::int64_t hopSamples = 0;  // 比べる側の元の sample（A は A の sample）での区間の長さ
    std::array<std::int64_t, static_cast<std::size_t> (DynamicsFact::count)> factHopSamples {};
    std::int64_t coverageSamples = 0; // longest actually grouped A observation
    std::size_t size() const noexcept {
        std::size_t result=0; for (const auto& v:values) result=std::max(result,v.size()); return result;
    }
    std::int64_t hopOf(DynamicsFact fact) const noexcept {return factHopSamples[static_cast<std::size_t>(fact)];}
    void setHop(DynamicsFact fact,std::int64_t hop) noexcept {factHopSamples[static_cast<std::size_t>(fact)]=hop;}

    const std::vector<double>& operator[] (DynamicsFact fact) const noexcept { return values[static_cast<std::size_t> (fact)]; }
    std::vector<double>& operator[] (DynamicsFact fact) noexcept { return values[static_cast<std::size_t> (fact)]; }
};

// A：100 ms の bin（古い順）を binsPerHop ずつまとめる。最後の足りない端は捨てる（区間を短くしない）。
DynamicsHops aggregateHops (const KirinReferenceVisualBin* bins, std::size_t count, int binsPerHop, int channels);

// C・V：Kirin OS の詳しい値を、元の曲の [startSample, endSample) に入る区間で切り出す（区間が丸ごと入るもの）。
DynamicsHops kirinHops (const RuntimeDetailedMeasurement&, std::int64_t startSample, std::int64_t endSample);
/// Group A once per distinct comparison hop. Unsupported hop leaves only C.
DynamicsHops comparableAHops(const DynamicsHops& other,const KirinReferenceVisualBin* bins,
                             std::size_t count,int channels,std::int64_t rate);

struct FactRange
{
    double p10 = std::numeric_limits<double>::quiet_NaN();
    double median = std::numeric_limits<double>::quiet_NaN();
    double p90 = std::numeric_limits<double>::quiet_NaN();
    int count = 0;
    bool valid() const noexcept { return count > 0; }
};

// NaN を除いた値の p10・中央値・p90（nearest-rank：Kirin OS の Cue の集計と同じ並べ方）。
FactRange rangeOf (const std::vector<double>&);

// A の 100 ms の bin を貯める（既定 60 秒、A の表示窓用は最大 10 分）（Reference の観測スレッドだけ。Audio Thread では動かさない）。
// 途切れ（シーク・停止・形式の変化・壊れた値）では捨てて、新しい計器で数え直す（LUFS の窓を前の音から続けない）。
class DynamicsTicks
{
public:
    static constexpr int capacity = 600;
    explicit DynamicsTicks (int limitTicks = capacity) : limit (std::clamp (limitTicks, 1, 6000)) {}
    ~DynamicsTicks();
    DynamicsTicks (const DynamicsTicks&) = delete;
    DynamicsTicks& operator= (const DynamicsTicks&) = delete;
    // interleaved の frames × channels（1〜2 ch、8 kHz〜768 kHz）。レート・ch 数が変われば作り直す。
    void push (const float* interleaved, int frames, int rate, int channels);
    void reset() noexcept;
    // 古い順の bin（100 ms ごとに新しくなる。無ければ null）。
    std::shared_ptr<const std::vector<KirinReferenceVisualBin>> bins() const noexcept { return published; }
    int channels() const noexcept { return meterChannels; }
    int pendingSamples() const noexcept { return fill; }

private:
    KirinReferenceVisualMeter* meter = nullptr;
    int limit = capacity, meterRate = 0, meterChannels = 0, fill = 0, silentTicks = 0;
    std::vector<KirinReferenceVisualBin> held;
    std::shared_ptr<const std::vector<KirinReferenceVisualBin>> published;
};

inline int exactTicksPerHop (std::int64_t sourceHop, std::int64_t rate) noexcept
{
    if (rate < 10 || rate % 10 != 0 || sourceHop <= 0 || sourceHop % (rate / 10) != 0) return 0;
    const auto ticks = sourceHop / (rate / 10);
    return ticks <= DynamicsTicks::capacity ? static_cast<int> (ticks) : 0;
}
}
