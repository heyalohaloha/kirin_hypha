#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceIdleWatch.h"

// 使っていない役の見回りを静かにする（軽さ）。鳴っている・鳴らす準備がある・画面が出ている・返事を待つ間は、
// これまでと同じ間隔のまま。静かな間も、命令（notify）と Kirin OS の書き替え（見張り）ですぐ戻る。
namespace hypha::reference_audition
{
namespace
{
    constexpr double settleMs = 5000.0;         // 最後に用があってから静かになるまで
    constexpr double quietRefreshMs = 60000.0;  // 静かな間の念のための見直し（書き替えは見張りで分かる）
}

void RuntimeV2Controller::setPresentedDemand (bool presented) noexcept
{
    if (presentedDemand.exchange (presented, std::memory_order_acq_rel) != presented) notify();
}

// 作業スレッドだけが呼ぶ。今 10 ms の見回りを要る理由が 1 つでもあれば false。
bool RuntimeV2Controller::nothingNeedsService (const Configuration& configuration) const
{
    if (! configuration.identity.library || configuration.generation != appliedConfigurationGeneration
        || presentedDemand.load (std::memory_order_acquire) || metricObservationEnabled.load (std::memory_order_acquire)
        || bSelected.load (std::memory_order_acquire) || returningToA() || normalAudible.load (std::memory_order_acquire)
        || blind.ongoing() || blind.auditioning() || contentObservationDemands.load (std::memory_order_acquire) != 0
        || auditionReturnPending.load (std::memory_order_acquire) || blindGateReleasePendingToken.load() != 0
        || (! versionComparison && activeABinding.has_value())  // A の取り込みを読む
        || preparedWorkspace.has_value()
        || songBankRetiringSinceMs != 0 || sourceCheckBlocked
        || (positionSearch.search.valid() && ! positionSearch.announced))
        return false;
    const juce::ScopedLock lock (stateLock);
    return requestedSelection.generation == appliedSelectionGeneration.load (std::memory_order_acquire)
        && ! pendingRecoveryRequest && ! pendingPresetSelectionRequest && ! pendingCandidatePreparationRequest
        && pendingLibraryOpen == juce::File() && auditionEventSessions.empty() && ! blindEventSession
        && ! heldSelection.valid && ! versionReattachIntent && recoveryStatusExpiresAtMs == 0
        && presetSelectionStatusExpiresAtMs == 0 && candidatePreparationStatusExpiresAtMs == 0;
}

// 裏で走る音源の確かめ。走る間は静かにしないが、終われば待たずに静かへ戻る（欠けた音源の定期の再試行で
// 5 秒の余韻を作らない）。
bool RuntimeV2Controller::checkingBehind() const
{
    return sourceVerification.check.valid() || songPreload.check.valid() || sourceRecheckSoon;
}

// 静かな間の見直しは、Kirin OS の書き替え・60 秒・読み直しの時刻・確かめ直しの時刻の 4 つ。戻り値は次の見回りまでの待ち（ms）。
int RuntimeV2Controller::quietTick (const Configuration& configuration, int& untilPoll)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const bool quiet = nothingNeedsService (configuration) && ! checkingBehind() && now - lastNeededMs >= settleMs;
    if (quiet != quietNow)
    {
        quietNow = quiet;
        pages.setQuiet (quiet); preparedPages.setQuiet (quiet);
        // quietStamp は最後に読む直前の印のまま使う。ここで取り直すと、読んだ後・静かになる前の書き替えを見逃す。
        if (quiet) quietRefreshedMs = now;
        else untilPoll = 0;
    }
    if (! quiet) return 0;
    const auto stamp = idleLibraryStamp (root, now);
    // 共有の見張りと重なった確かめ直しは、静かな間も予定の時刻に行う（数えの untilPoll はここで上書きされる）。
    const bool due = (recheckAtMs > 0.0 && now >= recheckAtMs)
        || stamp != quietStamp || now - quietRefreshedMs >= quietRefreshMs
        || (sourceRetryAtMs != 0 && juce::Time::currentTimeMillis() >= sourceRetryAtMs
            && now - quietRefreshedMs >= 1000.0);
    if (due) { quietStamp = stamp; quietRefreshedMs = now; }
    untilPoll = due ? 0 : 1;
    return 1000;
}

// 待つ直前に決め直す。この回の仕事で確かめ直しの予定や裏の確かめが始まった時、1 秒待って遅らせない。
int RuntimeV2Controller::quietWaitNow (int planned, int busyWaitMs) const
{
    if (checkingBehind()) return busyWaitMs;
    if (recheckAtMs <= 0.0) return planned;
    const auto left = juce::roundToInt (recheckAtMs - juce::Time::getMillisecondCounterHiRes()) + 1;
    return juce::jlimit (juce::jmin (busyWaitMs, planned), planned, left);
}
}
