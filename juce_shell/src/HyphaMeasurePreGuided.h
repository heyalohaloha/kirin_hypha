#pragma once

#include <juce_core/juce_core.h>

// PRE を選んでいない時の 2 つの理由。画面の部品（PluginEditor を含まない）からも読むので、この 1 つだけを分ける。
namespace hypha::measure_face
{
inline bool preGuided (const juce::String& code)
{
    return code == "BLOCKED NO PRE CHOSEN" || code == "BLOCKED NO PRE FOUND";
}
// 次に押す物は 1 つ：選べる PRE があれば右上の枠、無ければ PRE を挿す。読み切れない時は「無い」と言わない。
constexpr bool preGuideOffersChoice (int selectablePre, bool listComplete) noexcept
{ return selectablePre > 0 || ! listComplete; }
}
