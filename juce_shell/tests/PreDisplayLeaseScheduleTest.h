#pragma once
#include "../src/pre_display/PreDisplayLeaseSchedule.h"
#include "../src/pre_display/PreDisplayPresence.h"
#include <vector>

// 偽の時計で 60 秒回す。書きの回数・期限が切れる瞬間が無い事・組の替わりの即時の書き・読み手の有無の切り替え。
namespace hypha::tests
{
    template <class Require> void verifyPreDisplayLeaseSchedule (const juce::File& root, Require require)
    {
        namespace pd = pre_display;
        pd::RuntimeIdentity identity;
        identity.instanceId = "lease-instance"; identity.projectUuid = "lease-project";
        identity.runtimeInstanceId = "lease-runtime"; identity.hostProcessId = 1;

        struct Written { std::int64_t at; std::int64_t lease; };
        std::vector<Written> writes;
        pd::LeaseSchedule schedule;
        std::int64_t now = 100'000, expires = 0;
        bool succeed = true;
        const auto step = [&] (bool read)
        {
            schedule.service (now, read, identity, [&] (bool unread)
            {
                const auto lease = unread ? pd::unreadLeaseMs : pd::readLeaseMs;
                writes.push_back ({ now, lease });
                if (succeed) expires = now + lease;
                return succeed;
            });
        };

        // 読み手がいない 60 秒：800 ms の見回り。書くのは 3000 ms を超えた最初の回（3200 ms ごと）。
        for (const auto end = now + 60'000; now < end; now += 800)
        {
            step (false);
            require (expires > now + 800, "unread lease never lapses between wakes");
        }
        require (writes.size() == 19, "unread writes about once per 3 seconds");
        for (std::size_t i = 0; i < writes.size(); ++i)
            require (writes[i].lease == pd::unreadLeaseMs && (i == 0 || writes[i].at - writes[i - 1].at == 3'200),
                     "unread lease is 6 seconds, renewed every 3.2 seconds");

        const auto immediate = [&] (const char* message)
        {
            const auto before = writes.size();
            now += 800; step (false);
            require (writes.size() == before + 1, message);
        };
        now = writes.back().at;
        identity.workId = "work"; identity.bindingId = "binding"; immediate ("a new pair is written at once");
        identity.bindingId = "binding-2"; immediate ("a new binding is written at once");
        identity.workId = {}; identity.bindingId = {}; immediate ("a released pair is written at once");
        identity.name = "vocal"; immediate ("a new name is written at once");

        // Kirin OS が新しく接続を頼んだ回は、期限を待たずに 1 回だけ書く。次の回はまた静か。
        {
            const auto before = writes.size();
            now += 800;
            schedule.service (now, false, identity, [&] (bool unread)
                { writes.push_back ({ now, unread ? pd::unreadLeaseMs : pd::readLeaseMs }); return true; }, true);
            require (writes.size() == before + 1 && writes.back().lease == pd::unreadLeaseMs,
                     "a new connection request is answered at once, with the long lease");
            now += 800; step (false);
            require (writes.size() == before + 1, "and the next wake is quiet again");
        }

        // 読んでいる間は毎回（短い期限）。読み手がいなくなった回は待たずに長い期限で書き直す。
        writes.clear();
        for (int i = 0; i < 4; ++i) { now += 500; step (true); }
        require (writes.size() == 4 && writes.back().lease == pd::readLeaseMs, "read writes every time, short lease");
        immediate ("the first unread wake replaces the short lease");
        require (writes.back().lease == pd::unreadLeaseMs, "and it is long");

        // 書けなかった回は次の見回りでもう 1 度。
        identity.name = "vocal-2"; succeed = false; immediate ("attempt");
        succeed = true; immediate ("a failed write is retried at the next wake");

        // 1.0 の形（runtime の番号が無い）は期限も間隔も今まで通り。
        identity.runtimeInstanceId = {}; writes.clear();
        for (int i = 0; i < 5; ++i) { now += 800; step (false); }
        require (writes.size() == 5 && writes.back().lease == pd::readLeaseMs, "legacy form keeps 1500 ms");

        // 実際の file：同じ時刻を capability と presence に入れ、期限は 6000 ms。
        identity.runtimeInstanceId = "lease-runtime";
        const auto destination = root.getChildFile ("lease-schedule");
        pd::ClockSnapshot clock; clock.sampleRate = 48000.0;
        require (pd::writeCapability (destination, identity, 200'000, pd::unreadLeaseMs)
                 && pd::writePresence (destination, identity, clock, 200'000, 200'000, pd::unreadLeaseMs),
                 "publish long leases");
        for (const auto* shelf : { "capability", "presence" })
        {
            const auto value = juce::JSON::parse (destination.getChildFile (shelf).getChildFile ("lease-runtime.json"));
            require (static_cast<juce::int64> (value.getProperty ("observed_at_ms", {})) == 200'000
                     && static_cast<juce::int64> (value.getProperty ("lease_expires_at_ms", {})) == 206'000,
                     "published observation and expiry");
        }
    }
}
