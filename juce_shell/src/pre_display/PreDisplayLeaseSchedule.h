#pragma once
#include "PreDisplayModel.h"
#include <cstdint>

// presence と capability を書く間合い（読む側は Kirin OS 1.7.0・1.8.0 の同じ決まり）。画面が読んでいる間は見回りの
// たびに短い期限（1500 ms）で書く。読み手がいない間は長い期限（6000 ms、1.0 の形は 1500 ms のまま）で 3000 ms に
// 1 回。組・work・binding・名が替わった時、短い期限で書いた後に読み手がいなくなった時、Kirin OS が新しく接続を
// 頼んだ時（asked）は、待たずに書く。
namespace hypha::pre_display
{
    constexpr std::int64_t readLeaseMs = 1'500, unreadLeaseMs = 6'000, unreadWriteMs = 3'000;

    // 1.0 の形は observed_at_ms が無く、読む側が「期限 - 1500 ms」を書いた時刻と見なすので伸ばさない。
    inline bool longLeaseAllowed (const RuntimeIdentity& identity)
    { return identity.runtimeInstanceId.isNotEmpty(); }

    inline juce::String leaseKey (const RuntimeIdentity& identity)
    {
        juce::String key;
        for (const auto* part : { &identity.runtimeInstanceId, &identity.instanceId, &identity.projectUuid,
                                  &identity.dawSessionUuid, &identity.workId, &identity.bindingId,
                                  &identity.name, &identity.pluginVersion })
            key << *part << '\n';
        key << static_cast<int> (identity.role);
        return key;
    }

    class LeaseSchedule
    {
    public:
        // write(unread) は capability、presence の順に同じ時刻で書き、両方書けた時だけ true。
        template <class Write>
        void service (std::int64_t nowMs, bool beingRead, const RuntimeIdentity& identity, Write&& write, bool asked = false)
        {
            const auto key = leaseKey (identity);
            const bool unread = ! beingRead && longLeaseAllowed (identity);
            if (! asked && unread && longLease && key == writtenKey && nowMs >= writtenAtMs
                && nowMs - writtenAtMs < unreadWriteMs)
                return;
            const bool written = write (unread);
            longLease = written && unread;
            writtenAtMs = nowMs;
            writtenKey = key;
        }

    private:
        juce::String writtenKey;
        std::int64_t writtenAtMs = 0;
        bool longLease = false;
    };
}
