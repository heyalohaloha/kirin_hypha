#pragma once

// APP を入れない組み立てでも、REFERENCE の入口が同じ訳を言えるように 1 か所に置く。
namespace hypha::reference_ui
{
// TRACK/STEM を選んだままの APP。釦・入口・比較メニュー・指の説明で同じ訳を言う。
inline constexpr const char* appNeedsTwoMixReason = "APP works in 2MIX / Choose 2MIX above";
}
