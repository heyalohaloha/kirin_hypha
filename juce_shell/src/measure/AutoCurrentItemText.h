#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace hypha::measure_face::current_item
{
// Descriptive schema for the editor only. No values in this table are
// recipe codes, route evidence, or an eligibility decision.
enum class Item
{
    Safety, Sync, Sweep, Pink, AttackRelease, Step, Burst, Harmonics18, Harmonics6,
    NoiseFloor, Thdn, Smpte, TwinTone, HarmonicSweep, Alias, Left, Right, Mid,
    Side, Loudness, TruePeak, TruePeakPair, Hardware, Cpu,
    LowHarmonics, LowModulation, LowStep, Gain, Static, HistoryGain, HistoryStatic, count
};

struct Name { const char* en; const char* ja; };
inline constexpr Name names[] {
    {"Setup check", u8"準備の確認"}, {"Timing", u8"時間合わせ"},
    {"Frequency sweep", u8"周波数スイープ"}, {"Broadband response", u8"全帯域の応答"},
    {"Attack and release", u8"立ち上がりと戻り"}, {"Level step", u8"段差の応答"},
    {"Short burst", u8"短い音の応答"}, {"Harmonics", u8"倍音"}, {"Harmonics", u8"倍音"},
    {"Noise floor", u8"ノイズ床"}, {"Distortion and noise", u8"歪みとノイズ"},
    {"Two-tone distortion", u8"二音の歪み"}, {"Two-tone response", u8"二音の応答"},
    {"Harmonic sweep", u8"倍音スイープ"}, {"Aliasing", u8"折り返しの歪み"},
    {"Left response", u8"左の応答"}, {"Right response", u8"右の応答"},
    {"Mid response", u8"中央の応答"}, {"Side response", u8"左右差の応答"},
    {"Loudness", u8"ラウドネス"}, {"True peak", u8"True Peak"},
    {"Paired true peak", u8"両側のTrue Peak"}, {"Device response", u8"機器の応答"},
    {"Processing time", u8"処理時間"}, {"Low harmonics", u8"低域の倍音"},
    {"Low modulation", u8"低域による変調"}, {"Low step response", u8"低域の段差応答"},
    {u8"Level × frequency", u8"レベル×周波数"},
    {"Level response", u8"レベル応答"}, {"Level and history", u8"レベルと履歴"},
    {"History response", u8"履歴の応答"},
};
static_assert (sizeof (names) / sizeof (names[0]) == static_cast<std::size_t> (Item::count));

struct Observation
{
    Item item = Item::count;
    std::uint64_t run {}, stage {};
    unsigned ordinal {};
};
enum class Phase { pending, active, stopped, complete, unknown };

inline const Name* currentName (Observation source, Phase phase, std::uint64_t currentRun,
                                std::uint64_t currentStage, unsigned currentOrdinal) noexcept
{
    const auto n = static_cast<std::size_t> (source.item);
    if (phase != Phase::active || ! currentRun || ! currentStage || ! currentOrdinal
        || source.run != currentRun || source.stage != currentStage || source.ordinal != currentOrdinal
        || n >= static_cast<std::size_t> (Item::count)) return nullptr;
    return names + n;
}

enum class Placement { hidden, name, withObservedValues };
constexpr Placement choosePlacement (bool confirmed, double nameWidth, double fullWidth,
                                     double available) noexcept
{
    return ! confirmed || !(nameWidth > 0.) || !(available >= nameWidth) ? Placement::hidden
         : fullWidth >= nameWidth && available >= fullWidth ? Placement::withObservedValues : Placement::name;
}
}
