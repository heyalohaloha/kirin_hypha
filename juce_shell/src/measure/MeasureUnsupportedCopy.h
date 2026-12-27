#pragma once
#include <string_view>
namespace hypha::measure_face
{
inline constexpr auto unverifiedStoppedCopy = "BLOCKED STOPPED HOST NOT LISTED";
constexpr bool showUnverifiedStoppedCopy (bool knownNotListed, bool idleStoppedMode, std::string_view reason) noexcept
{
    if (! knownNotListed || ! idleStoppedMode) return false;
    // This is copy for setup conditions, never a replacement for a live
    // safety, explicit playback, wrong pair, active take or mute-tail notice.
    return reason == "BLOCKED BUFFER" || reason == "BLOCKED BUFFER SOURCE"
        || reason == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY"
        || reason == "BLOCKED STUDIO PRO DEVICE BUFFER" || reason == "BLOCKED STUDIO NO RECENT PROCESSING"
        || reason == "BLOCKED CLOCK" || reason == "BLOCKED AU TRANSPORT" || reason == "BLOCKED AU NO CALLBACK"
        || reason == "BLOCKED AU RENDER CLOCK" || reason == "BLOCKED AU POSITION"
        || reason == "BLOCKED REAPER DEVICE BUFFER" || reason == "BLOCKED REAPER AU DEVICE SOURCE"
        || reason == "BLOCKED REAPER NO RECENT PROCESSING" || reason == "BLOCKED REAPER FAMILY"
        || reason == "BLOCKED AAX TRANSPORT UNCONFIRMED" || reason == "BLOCKED AAX PLAYBACK ENGINE"
        || reason == "BLOCKED AAX MAC OUTPUT BUFFER" || reason == "BLOCKED AAX NO RECENT PROCESSING"
        || reason == "BLOCKED WIN SIGNAL FAMILY" || reason == "BLOCKED WIN SIGNAL CLOCK"
        || reason == "BLOCKED WIN SIGNAL BUFFER" || reason == "BLOCKED ADMISSION"
        // 次に押しても始まらないので、準備待ち・PRE 選びの案内も同じ扱いにする。
        || reason == "BLOCKED CONTROL" || reason == "BLOCKED NO PRE CHOSEN" || reason == "BLOCKED NO PRE FOUND";
}
// 対応表に無い DAW と形式では停止中の測定は始まらない。設定の案内も準備待ちも出さず、その 1 文にする。
// 再生中・出力・消音などの今の状態の知らせは、上の並びに無いので置き換えない。
constexpr bool substituteUnverifiedStoppedCopy (bool knownNotListed, bool idleStoppedMode,
                                               std::string_view reason) noexcept
{
    return showUnverifiedStoppedCopy (knownNotListed, idleStoppedMode, reason);
}
}
