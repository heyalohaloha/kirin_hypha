#pragma once

#include "HyphaMeasurePreGuided.h"
#include "HyphaPairLabels.h"
#include "PluginProcessor.h"

namespace hypha::measure_face
{
// PRE を選んでいないあいだは、待つ文ではなく次の 1 手を言う。始める条件は変えない（説明の字だけ）。
class PreGuide
{
public:
    juce::String explain (KirinHyphaProcessorBase& processor, const juce::String& code)
    {
        // 再生中・録音中・出力中などは、その理由を先に言う。
        if (processor.pairStatus() != KIRIN_PAIR_STATUS_UNPAIRED
            || code == "BLOCKED POST" || code == "BLOCKED MODE" || code.contains ("PLAYING")
            || code.contains ("RECORDING") || code.contains ("OUTPUT") || code.contains ("OFFLINE")
            || code.contains ("MUTES") || code.contains ("OTHER MEASUREMENT"))
            return code;
        const auto now = juce::Time::getMillisecondCounter();
        if (! asked || now - askedAt > 1000u) // 候補の一覧は重いので 1 秒に 1 回
        {
            bool complete = false;
            const auto found = processor.enumeratePreCandidates (&complete);
            bool claimsComplete = false;
            const auto claims = processor.enumeratePostPairClaims (&claimsComplete);
            const pair_labels::ClaimIndex claimed (processor.instanceId(), claims);
            int selectable = 0; // 他の POST が使っている PRE は選べない
            for (const auto& candidate : found) selectable += claimed.claimed (candidate) ? 0 : 1;
            listed = preGuideOffersChoice (selectable, complete && claimsComplete);
            asked = true;
            askedAt = now;
        }
        return listed ? "BLOCKED NO PRE CHOSEN" : "BLOCKED NO PRE FOUND";
    }

private:
    std::uint32_t askedAt = 0;
    bool asked = false, listed = false;
};
}
