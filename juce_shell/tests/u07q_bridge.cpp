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
    // A later report is not the original interruption, and it does not prove release.
    if (run->observedHostFlags.load() != 0) return 6;
    run->abort (8, 11);
    run->noteHostFlags (Run::observedOffline);
    run->abort (12, 12);
    run->noteHostFlags (Run::observedBypass | Run::observedRecord);
    if (run->reason.load() != 8 || run->interruptedAt.load() != 11 || run->releasedAt.load() != 0
        || run->observedHostFlags.load() != (Run::observedOffline | Run::observedBypass | Run::observedRecord)) return 7;
    if (makeRun (session.get(), binding, 1)) return 8;
    api.trial_stop (owner);
    return 0;
}
