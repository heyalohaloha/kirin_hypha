#include "ReaperFixture.h"
#include "W5LinearPdcGenerationTest.h"
#include "../ProductTestClock.h"
#include "../../src/live_compare/ReaperChainReader.h"
#include "../../src/live_compare/ReaperAutomaticPairTrack.h"
#include "../../src/live_compare/ReaperTransportWitness.h"
#include <string>
#include <thread>
using namespace reaper_fixture;
namespace
{
int trackToken, projectToken;
struct Fake
{
    bool playing = true, valid = true, duplicate = false, fail = false, malformed = false;
    bool container = false, off = false, external = false, changing = false, closedIdentity = false;
    bool candidate = false, prefixEffect = false, postOnly = false, noPre = false, invalidInteger = false; int hardwareSlot = -1;
    int input = 0, parallel = 0, mode = 1, oversample = 0, chainOversample = 0, revision = 1, channels = 2;
    std::uint32_t delay = 4096;
    int fill = -1, report = -1;
    std::array<std::array<unsigned char, 16>, 8> guid {};
    Fake() { for (unsigned i = 0; i < guid.size(); ++i) guid[i][0] = static_cast<unsigned char> (i + 1); }
} fake;
bool named (void*, int slot, const char* key, char* out, int size)
{
    const auto roleSlot = slot - (fake.prefixEffect ? 1 : 0);
    const std::string name (key); std::string value;
    if (fake.fail && name == "chain_pdc_actual") return false;
    if (name == "container_count" || name == "parent_container")
    { if (!fake.container) return false; value = "0"; }
    else if (name == "fx_type") value = "VST3";
    else if (name == "original_name") value = (fake.external || slot == fake.hardwareSlot) ? "ReaInsert (Cockos)" : "Test effect";
    // REAPER 7.71 reports "<path><id>{<class id>" with no closing brace; older forms close it.
    else if (name == "fx_ident") value = !fake.postOnly && !fake.noPre && (roleSlot == 0 || (roleSlot == 1 && fake.duplicate) || (fake.candidate && roleSlot == 2))
        ? (fake.closedIdentity ? "arbitrary-name.vst3<1{4B6972696E4879706861505245763031}>"
                               : "/plug-ins/arbitrary-name.vst3<1618689294{4B6972696E4879706861505245763031")
        : roleSlot == (fake.postOnly ? 0 : fake.candidate ? 4 : 2) ? (fake.closedIdentity ? "other-name.vst3<2{4B6972696E4879706861504F53547631}>"
                                           : "/plug-ins/other-name.vst3<650474387{4B6972696E4879706861504F53547631")
                    : "delay.vst3";
    else if (name == "chain_pdc_actual") value = fake.malformed ? "4294967296" : fake.invalidInteger ? "-1"
        : std::to_string (fake.fill >= 0 ? static_cast<std::uint32_t> (fake.fill) : fake.delay);
    else if (name == "chain_pdc_reporting" || name == "pdc")
        value = std::to_string (fake.report >= 0 ? static_cast<std::uint32_t> (fake.report) : fake.delay);
    else if (name == "chain_pdc_mode") value = std::to_string (fake.mode);
    else if (name == "parallel") value = std::to_string (fake.parallel);
    else if (name == "instance_oversample_shift") value = std::to_string (fake.oversample);
    else if (name == "chain_oversample_shift") value = std::to_string (fake.chainOversample);
    else return false;
    std::snprintf (out, static_cast<std::size_t> (size), "%s", value.c_str()); return true;
}
ReaperChainApi api()
{
    return {
        [] (void*, void*, const char*) { return fake.valid; }, [] (void*) { return fake.postOnly ? 1 : (fake.candidate ? 5 : 3) + (fake.prefixEffect ? 1 : 0); },
        [] (void*) { return fake.input; }, named,
        [] (void*, int slot) -> const void* { return fake.guid[static_cast<std::size_t> (slot)].data(); },
        [] (void*) -> const void* { return fake.guid[7].data(); },
        [] (void*, int) { return !fake.off; }, [] (void*, int) { return false; },
        [] (void*) { return fake.playing ? 1 : 0; }, [] (void*) { return fake.changing ? ++fake.revision : fake.revision; },
        [] (void*, const char* key) { return std::string (key) == "I_NCHAN" ? static_cast<double> (fake.channels) : 0.0; },
        [] (void*) { return 1.0; }
    };
}
auto read() { return readReaperChain (api(), &projectToken, &trackToken, nullptr, 987); }
auto readReturn() { return readReaperChain (api(), &projectToken, &trackToken, nullptr, 987, nullptr, true); }
void reader()
{
    require (read().valid, "main chain including slot zero binds by class/GUID, not display name");
    fake.closedIdentity = true; require (read().valid, "a closing brace after the class id is also accepted"); fake = {};
    for (const char* other : { "/x.vst3<1{4B6972696E4879706861505245763031AB", "/4B6972696E4879706861505245763031.vst3<1{00",
                               "/x.vst3<1{4B6972696E4879706861505245763031>", "4B6972696E4879706861505245763031" })
        require (!reaperIdentityNamesClass (other, "4B6972696E4879706861505245763031"),
                 "only an exact class id after '{' and before the end or '}' names a role");
    require (reaperIdentityNamesClass ("/p/Kirin Hypha PRE.vst3<1618689294{4B6972696E4879706861505245763031",
                                       "4B6972696E4879706861505245763031"), "REAPER's measured identity names PRE");
    const auto original = read();
    const auto originalReturn = readReturn();
    require (originalReturn.valid && !originalReturn.same (original), "return observations have distinct fingerprints");
    for (int mode : { 0, 1 })
    {
        fake = {}; fake.postOnly = mode == 0; fake.noPre = mode == 1;
        require (!read().valid && readReturn().valid, "return accepts POST alone or effects without PRE");
    }
    for (int mode : { 0, 1 })
    {
        fake = {}; (mode == 0 ? fake.oversample : fake.chainOversample) = 1;
        require (!read().valid && readReturn().valid && !readReturn().same (originalReturn),
                 "return fingerprints each oversampling setting without authorizing comparison");
    }
    fake = {}; fake.delay = ReaperTimingLimits::delay + 1;
    require (!read().valid && readReturn().valid, "return accepts a larger current host delay");
    fake = {}; fake.invalidInteger = true; require (!readReturn().valid, "return rejects malformed integers");
    fake = {}; fake.malformed = true; require (!readReturn().valid, "return rejects integer overflow");
    fake = {}; fake.fail = true; require (!readReturn().valid, "return rejects missing API readings");
    fake = {}; fake.changing = true; require (!readReturn().valid, "return rejects edits during reading");
    fake = {}; fake.off = true; require (!readReturn().valid, "return rejects disabled POST");
    fake = {};
    for (auto reason : { ReaperChainRestriction::channels, ReaperChainRestriction::inputFx,
                         ReaperChainRestriction::pdcMode, ReaperChainRestriction::routing })
    {
        if (reason == ReaperChainRestriction::channels) fake.channels = 4;
        if (reason == ReaperChainRestriction::inputFx) fake.input = 1;
        if (reason == ReaperChainRestriction::pdcMode) fake.mode = 0;
        if (reason == ReaperChainRestriction::routing) fake.parallel = 1;
        ReaperChainRestriction actual {};
        require (!readReaperChain (api(), &projectToken, &trackToken, nullptr, 987, &actual).valid
                 && actual == reason && *reaperRestrictionText (actual), "unsupported tracks have a concrete non-RT reason");
        fake = {};
    }
    for (bool enabled : { false, true }) for (bool interested : { false, true }) for (bool playing : { false, true })
        require (reaperMonitorRequired (enabled, interested, playing) == (enabled && interested && playing),
                 "only a playing instance needed for preparation or audition polls the host API");
    ++fake.revision; require (read().same (original), "unrelated project edits do not change the chain fingerprint"); fake = {};
    fake.changing = true; require (!read().valid, "an edit during one read rejects that observation"); fake = {};
    fake.playing = false; require (!read().valid, "actual success before playback is rejected"); fake = {};
    fake.duplicate = fake.candidate = true; require (!read().valid, "more than two PREs rejected"); fake = {};
    fake.valid = false; require (!read().valid, "stale parent rejected"); fake = {};
    fake.input = 1; require (!read().valid, "input chain cannot impersonate main slot"); fake = {};
    fake.fail = true; require (!read().valid, "missing API is not zero"); fake = {};
    fake.malformed = true; require (!read().valid, "overflow rejected"); fake = {};
    fake.container = true; require (!read().valid, "container rejected"); fake = {};
    fake.external = true; require (read().valid, "hardware latency remains observable independently of substitution"); fake = {};
    fake.parallel = 1; require (!read().valid, "parallel rejected"); fake = {};
    fake.mode = 2; require (!read().valid, "PDC ignore rejected"); fake = {};
    fake.oversample = 1; require (!read().valid, "oversampling rejected"); fake = {};
    fake.off = true; require (!read().valid, "bypassed endpoint rejected"); fake = {};
    std::swap (fake.guid[0], fake.guid[1]); require (!read().same (original), "GUID order changes proof"); fake = {};
    fake.delay = 0; require (read().valid && !read().same (original), "valid zero and changed delay"); fake = {};
    fake.fill = 3840;
    require (read().same (original) && read().delay == 4096, "a live fill below the report is the same legacy proof");
    require (!read().sameStrict (original), "equal legacy bound cannot hide a change in the raw W5 PDC read"); fake = {};
    fake.fill = 0; fake.report = 0;
    require (read().refilling (original) && read().delay == 0 && read().reported == 0, "a rebuilding chain reads zero"); fake = {};
    fake.fill = 8192; require (!read().refilling (original) && read().delay == 8192, "a rise is a new bound"); fake = {};
    std::swap (fake.guid[0], fake.guid[1]);
    fake.fill = 0; require (!read().refilling (original), "a lower reading of another chain is no refill"); fake = {};
    require (!readReaperChain (api(), &projectToken, &trackToken, &trackToken, 987).valid, "take refused");
    fake.candidate = true; fake.hardwareSlot = 3;
    require (read().valid, "ordinary pair observes the same serial chain after candidate END");
    require (readReaperChain (api(), &projectToken, &trackToken, nullptr, 987, nullptr, true).valid,
             "explicit A/B accepts hardware after PRE2 on the serial main chain");
    fake.hardwareSlot = 1;
    ReaperChainRestriction restriction {};
    require (readReaperChain (api(), &projectToken, &trackToken, nullptr, 987, &restriction).valid
        && restriction == ReaperChainRestriction::none,
        "hardware in A has the same current-chain observation as hardware in B");
    fake.prefixEffect = true; fake.hardwareSlot = 0;
    require (readReaperChain (api(), &projectToken, &trackToken, nullptr, 987, nullptr, true).valid,
             "hardware before PRE1 is part of x, not an insert in A");
    fake = {};
    auto incomplete = api(); incomplete.named = nullptr;
    require (!readReaperChain (incomplete, &projectToken, &trackToken, nullptr, 987).valid, "missing interface API");
    require (!readReaperChain (incomplete, &projectToken, &trackToken, nullptr, 987, nullptr, true).valid, "return rejects missing interface API");
}
void mailbox()
{
    hypha::tests::ProductTestClock time;
    ReaperPdcMailbox box;
    Host host;
    const auto reading = read();
    BlockClock b;
    auto callback = [&] (bool play = true, bool advance = true)
    {
        host.now = time.nanos(); b = host.block (host.postCounter, host.postPosition);
        b.playing = play; host.postPosition += frames;
        box.observe (b, rate, true); if (advance) time.advanceBlock (frames, rate);
    };
    auto poll = [&] (bool play = true)
    {
        ReaperCallbackWitness witness;
        require (box.witness (witness), "callback witness is coherent");
        box.publish (reading, witness, witness, play, time.nanos());
    };
    callback (false); poll (false); callback (false);
    require (b.runtimeChainA == 0, "preplay API value never reaches RT");
    callback(); poll(); callback(); require (b.runtimeChainA == 0, "single postplay read is insufficient");
    poll(); callback(); require (b.runtimeChainA == reading.chainA, "progressing postplay bound arrives on next callback");
    const auto revision = b.runtimeRevision;
    callback (false); poll (false); callback(); poll(); callback(); poll(); callback();
    require (b.runtimeChainA == reading.chainA && b.runtimeRevision == revision,
             "a stop or seek re-reads the same proof under the same revision");
    poll(); poll(); callback();
    require (b.runtimeChainA != 0, "repeat timer tick without another callback retains original expiry");
    for (int i = 0; i < 128; ++i) callback (true, false);
    require (b.runtimeChainA != 0, "128 callback burst does not fabricate elapsed wall time");
    poll(); callback(); require (b.runtimeRevision == revision, "identical polls do not change proof revision");
    time.advance (std::chrono::milliseconds (501)); callback();
    require (b.runtimeChainA == reading.chainA && b.runtimeExpired && b.runtimeRevision == revision, "expiry keeps identity but withholds permission");
    poll(); callback(); require (!b.runtimeExpired && b.runtimeRevision == revision, "same proof after expiry retains revision");
    // A timer tick can publish after this callback read its time. The block is older than
    // that token, and keeps the one its predecessor used rather than sounding unverified.
    poll(); host.now = time.nanos() - 1000; b = host.block (host.postCounter, host.postPosition);
    host.postPosition += frames; box.observe (b, rate, true); time.advanceBlock (frames, rate);
    require (b.runtimeChainA == reading.chainA && !b.runtimeExpired && b.runtimeRevision == revision,
             "a publication inside a callback never empties that block");
    box.invalidate(); callback(); require (b.runtimeChainA == 0, "prepare/host epoch fences old token");
    poll(); callback(); poll(); callback(); require (b.runtimeChainA != 0, "fresh epoch can reacquire evidence only");
    const auto settledRevision = b.runtimeRevision;
    const auto observe = [&] (const ReaperPdcObservation& value) {
        ReaperCallbackWitness witness; require (box.witness (witness), "live value callback witness");
        box.publish (value, witness, witness, true, time.nanos());
    };
    // A seek rebuilds the delay buffer and a loop wrap dips its fill: the proof never moves.
    auto rebuilding = reading; rebuilding.chainA ^= 4; rebuilding.delay = 0; rebuilding.reported = 0;
    for (int step = 0; step < 8; ++step)
    {
        auto next = rebuilding; next.delay = static_cast<std::uint32_t> (step) * 256u; next.chainB ^= static_cast<std::uint64_t> (step);
        observe (next); callback(); time.advance (std::chrono::milliseconds (50));
        require (b.runtimeChainA == reading.chainA && b.maximumDelaySamples == reading.delay
                 && b.runtimeRevision == settledRevision && !b.runtimeExpired,
                 "a refilling chain keeps its proof and its settled bound");
    }
    observe (reading); callback();
    require (b.runtimeChainA == reading.chainA && b.runtimeRevision == settledRevision, "the settled reading needs no new proof");
    // A latency that really fell stays low: after the refill allowance it is a changed proof.
    const auto settle = static_cast<int> (ReaperPdcMailbox::refillNanos / 50'000'000u);
    for (int step = 0; step < settle && b.runtimeChainA != 0; ++step)
    { observe (rebuilding); callback(); time.advance (std::chrono::milliseconds (50)); }
    require (b.runtimeChainA == 0, "a lower value that stays revokes the old proof");
    observe (rebuilding); callback();
    require (b.runtimeChainA == rebuilding.chainA && b.maximumDelaySamples == 0 && b.runtimeRevision != settledRevision,
             "a lower value that stays is a different proof");
    observe (reading); callback(); observe (reading); callback();
    require (b.runtimeChainA == reading.chainA && b.maximumDelaySamples == reading.delay, "the rise back is a new proof at once");
    auto changed = reading; changed.delay += 4096; changed.chainA ^= 8;
    const auto changedPoll = [&] {
        ReaperCallbackWitness witness; require (box.witness (witness), "changed callback witness");
        box.publish (changed, witness, witness, true, time.nanos());
    };
    changedPoll(); callback(); require (b.runtimeChainA == 0, "new API delay first revokes the old certificate");
    changedPoll(); callback();
    require (b.maximumDelaySamples == changed.delay && b.runtimeRevision != revision,
             "fresh changed bound is a different proof, never appended to old K");
    for (int i = 0; i < 400; ++i) callback (true, false);
    require (b.runtimeExpired, "processed-sample expiry also bounds an arbitrarily fast burst");
    callback (false); callback(); require (b.runtimeChainA == 0, "stop/play cannot reuse token");
}
void atomicSnapshot()
{
    AtomicWords<3> words;
    std::atomic<bool> done { false };
    std::thread writer ([&] { for (std::uint64_t i = 1; i < 100000; ++i) words.store ({ i, i * 3, i * 7 }); done.store (true); });
    while (!done.load())
    {
        std::array<std::uint64_t, 3> values {};
        if (words.load (values)) require (values[1] == values[0] * 3 && values[2] == values[0] * 7, "no torn token accepted");
    }
    writer.join();
}
}
// A fake REAPER: which project the FX sits in, and whether that project runs.
namespace fake_reaper
{
inline void* parent = nullptr;
inline int playA = 0, playB = 0, projectA = 0, projectB = 0;
inline hypha::live_compare::ReaperTransportSource source()
{
    return { &parent, [] (void*) { return parent; },
             [] (void* project) { return project == &projectA ? playA : playB; } };
}
}

static int reaperReadCases()
{
    using namespace hypha;
    using namespace hypha::live_compare;
    using Transport = ReaperTransport;
    using fake_reaper::parent; using fake_reaper::playA; using fake_reaper::playB;
    ReaperTransportWitness witness;
    void* const a = &fake_reaper::projectA;
    void* const b = &fake_reaper::projectB;
    parent = a; playA = 0; playB = 0;
    if (witness.read() != Transport::unknown) return 1; // not bound yet
    witness.bind (fake_reaper::source(), a, witness.generation());
    const void* seen = nullptr;
    if (witness.read (&seen) != Transport::stopped || seen != a) return 2;
    // Playback or recording is seen by the very next read, with no service in between.
    // GetPlayStateEx: &1 playing, &2 paused, &4 recording. Paused is neither of the two.
    for (const int state : { 1, 2, 3, 5, 6 })
    {
        playA = state;
        if (witness.read() != ((state & 2) != 0 ? Transport::paused : Transport::running)) return 3;
        playA = 0;
    }
    // Another project playing is not this FX's transport; another parent is not this value.
    playB = 1;
    if (witness.read() != Transport::stopped) return 4;
    parent = b;
    if (witness.read() != Transport::unknown) return 5;
    witness.bind (fake_reaper::source(), b, witness.generation());
    if (witness.read() != Transport::running) return 6;
    // A reprepare or bypass retires the binding, also one that began reading before it.
    const auto before = witness.generation();
    parent = a;
    witness.invalidate();
    witness.bind (fake_reaper::source(), a, before);
    if (witness.read() != Transport::unknown) return 7;
    witness.bind (fake_reaper::source(), a, witness.generation());
    if (witness.read() != Transport::stopped) return 8;
    witness.unbind();
    if (witness.read() != Transport::unknown) return 9;
    // A context that still says stopped loses to REAPER's playback, in product and U07Q alike.
    static_assert (signalTransport (1, false, false, Transport::running) == 2);
    static_assert (signalTransport (1, false, false, Transport::paused) == 3);
    static_assert (signalTransport (2, true, false, Transport::paused) == 3);
    static_assert (signalTransport (1, false, false, Transport::unknown) == 1);
    static_assert (signalTransport (1, false, false, Transport::stopped) == 1);
    // The context is one block behind REAPER's stop: no start yet, and no playing time.
    static_assert (signalTransport (2, true, false, Transport::stopped) == 3);
    static_assert (signalTransport (0, false, false, Transport::stopped) == 1);
    static_assert (signalTransport (0, false, true, Transport::stopped) == 0);
    static_assert (signalTransport (0, false, false, Transport::unknown) == 0);
    return 0;
}

int main()
{
    require (reaperReadCases() == 0, "REAPER play state is read in the block, for the bound project only");
    reader(); mailbox(); atomicSnapshot();
    w5_linear_pdc_test::w5_reaper_linear_pdc_generation();
    using hypha::live_compare::AutomaticPairTrack;
    using hypha::live_compare::automaticPairTrack;
    using hypha::live_compare::deferAutomaticPair;
    require (automaticPairTrack (1, 0, true, true) == AutomaticPairTrack::same, "exact ID on same track pairs normally");
    require (deferAutomaticPair (automaticPairTrack (0, 1, true, true)), "same-named remote exact ID does not pair automatically");
    require (deferAutomaticPair (automaticPairTrack (0, 0, true, true)), "complete current-project scan without this PRE must not auto-pair");
    require (! deferAutomaticPair (automaticPairTrack (0, 0, true, false)), "incomplete scan remains unknown");
    AutomaticPairTrackHistory<std::string> absent;
    require (absent.defer ("other-project", automaticPairTrack (0, 0, true, true))
        && absent.defer ("other-project", AutomaticPairTrack::unknown)
        && ! absent.defer ("other-project", AutomaticPairTrack::same),
        "only a positive same-track observation releases the complete-project exclusion");
    require (deferAutomaticPair (automaticPairTrack (0, 1, false, true)), "a changing track scan leaves manual choice");
    require (! deferAutomaticPair (automaticPairTrack (0, 1, true, false)), "incomplete scans cannot claim another track");
    require (! deferAutomaticPair (automaticPairTrack (1, 1, true, true)), "ambiguous cloned identity stays unknown");
    require (! deferAutomaticPair (AutomaticPairTrack::unknown), "unsupported host keeps ordinary automatic behavior");

    AutomaticPairTrackHistory<std::string> history;
    require (history.defer ("pre-1", AutomaticPairTrack::different)
             && history.defer ("pre-2", AutomaticPairTrack::different),
             "each distinct remote PRE requires a manual choice");
    require (history.defer ("pre-1", automaticPairTrack (0, 0, true, false))
             && history.defer ("pre-2", AutomaticPairTrack::moving)
             && ! history.defer ("pre-3", AutomaticPairTrack::unknown),
             "a second PRE and a partial rescan cannot erase an earlier track observation");
    require (! history.defer ("pre-1", AutomaticPairTrack::same)
             && ! history.defer ("pre-1", AutomaticPairTrack::unknown)
             && history.defer ("pre-2", AutomaticPairTrack::unknown),
             "moving one PRE to the POST track releases only its own restriction");
    std::puts ("REAPER API negatives, chain identity, callback mailbox, expiry and atomic coherence PASS");
}
