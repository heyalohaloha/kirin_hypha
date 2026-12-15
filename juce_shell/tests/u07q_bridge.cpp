#include "u07q/Bridge.h"

// Exercise the actual DLL/dylib and Rust ABI without a host or an audio device.
int main()
{
    using namespace hypha::u07q;
    const std::string row = R"({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":256,
        "buffer_frames":256,"precision":32,"channels":1})";
    const auto json = R"({"project":"project","pre_id":"first","post_id":"second","tone":false,"peak_dbfs":-20,"pin":)"
        + row + R"(,"pre":)" + row + R"(,"post":)" + row + "}";
    auto session = std::unique_ptr<Session, decltype (api.destroy)> (
        api.create (reinterpret_cast<const std::uint8_t*> (json.data()), json.size(), 1, 2, 3, 8, 9),
        api.destroy);
    if (! session) return 1;
    const receipts::Binding binding { 1, 2, 3, 4, 1, 2 };
    auto run = makeRun (session.get(), binding, 1);
    if (! run || ! run->owner || ! run->exchange) return 2;
    if (makeRun (session.get(), binding, 1)) return 3;
    auto* owner = run->owner.get();
    if (! api.trial_pre (owner) || ! api.trial_post (owner)) return 4;
    if (api.trial_ready (owner) || api.trial_start (owner, 1, 1500)) return 5;
    // Invalid inputs must not retain evidence from another attempt.
    TapAudit audit { 4, 9, 1, 2 };
    if (concludeWithAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, &audit) != 0
        || audit.state || audit.frame || audit.channel || audit.zeroSignChanges) return 6;
    if (concludeWithAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, nullptr) != 0
        || api.conclude (session.get(), owner, nullptr, nullptr, 0, 0, 0) != 0) return 7;
    api.trial_stop (owner);
    // First writer wins, including the metadata. No sleep or simulated
    // callback identifiers. Join both writers before inspecting the record.
    for (int i = 0; i < 64; ++i)
    {
        Run race;
        std::thread callback ([&] {
            race.callbackFailed (8, 333, tapB, Format { 5, 48000, 512, 2, 2, 32 },
                                 2, FailureKind::format);
        });
        race.preparationChanged (pre, 7, 9, 111);
        callback.join();
        if (! race.failed.load() || ! race.failurePublished.load() || race.reason.load() != 8) return 8;
        const auto& why = race.firstFailure;
        if (race.interruptedAt.load() == 111)
        {
            if (why.kind != FailureKind::preparation || why.actual != pre
                || why.pinnedRevision != 7 || why.seenRevision != 9 || why.observed.epoch) return 9;
        }
        else if (race.interruptedAt.load() != 333 || why.kind != FailureKind::format
                 || why.actual != tapB || why.observed.epoch != 5 || why.pinnedRevision) return 10;
    }
    return 0;
}
