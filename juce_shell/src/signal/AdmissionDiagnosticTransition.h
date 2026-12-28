#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace hypha::signal_product
{
// Control-thread only. A recurrence after a different reason is a new
// observation. Changes in the passive callback's sequence are not.
struct AdmissionDiagnosticTransition
{
    using Key = std::array<std::uint64_t, 4>;
    bool needed (Key key, std::string_view reason) const noexcept
    {
        return ! valid || key != last || reason != text;
    }
    void delivered (Key key, std::string_view reason)
    {
        last = key;
        text = reason;
        valid = true;
    }
    void reset() noexcept { valid = false; }
private:
    Key last {};
    std::string text;
    bool valid {};
};
// 同じ中身の行が続く時は、初めの 1 行だけを書き、続いた回数は中身が変わった時と
// 続いている間の 1 分ごとに 1 行で出す（字の上限を数分で使い切らない）。
struct AdmissionDiagnosticRepeat
{
    struct Outcome { bool write; std::uint64_t repeated; }; // repeated: 0 でなければ回数の行を先に書く
    Outcome observe (std::string_view content, std::uint32_t nowMs)
    {
        if (content != last)
        {
            const auto before = count;
            last = content;
            count = 0;
            since = nowMs;
            return { true, before };
        }
        ++count;
        if (static_cast<std::uint32_t> (nowMs - since) < 60000u) return { false, 0 };
        const auto soFar = count;
        count = 0;
        since = nowMs;
        return { false, soFar };
    }
    void forget() noexcept { last.clear(); count = 0; } // 書けなかった行は次にもう一度書く
private:
    std::string last;
    std::uint64_t count {};
    std::uint32_t since {};
};
// Metadata only: codes match HostEvidence; 4 is a pair-local coordinate.
constexpr const char* stoppedDiagnosticClock (unsigned source) noexcept
{
    switch (source)
    {
        case 1: return "native_vst3";
        case 2: return "native_au";
        case 3: return "native_aax";
        case 4: return "stopped_relative";
        default: return "not_observed";
    }
}
constexpr std::uint64_t stoppedDiagnosticWorker (std::uint64_t pairBegin, std::uint64_t expectedEnd,
                                                std::uint64_t actualEnd, bool workersSame) noexcept
{
    // Never infer correspondence from arrival alone, and never expose worker IDs.
    return pairBegin <= (UINT64_MAX >> 2) && expectedEnd == actualEnd && actualEnd > pairBegin
        ? (pairBegin << 2) | (workersSame ? 1u : 2u) : 0;
}
constexpr std::string_view stoppedDiagnosticWorkerLabel (std::uint64_t tagged) noexcept
{
    return (tagged & 3u) == 1 ? "same" : (tagged & 3u) == 2 ? "different" : "not_observed";
}
constexpr std::size_t admissionSegmentLimit = 128u * 1024u;
constexpr bool appendFitsDiagnosticSegment (std::size_t oldBytes, std::size_t bytes) noexcept
{
    return oldBytes <= admissionSegmentLimit && bytes <= admissionSegmentLimit - oldBytes;
}
}
