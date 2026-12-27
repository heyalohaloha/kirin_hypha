// A fake REAPER, one wiring per case: when may one press be offered?
#include "../../src/live_compare/ReaperDirectSend.h"
#include "../../src/live_compare/ReaperSoleWayOut.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace hypha::live_compare;

namespace
{
constexpr const char* preClass = "4B6972696E4879706861505245763031";
constexpr const char* postClass = "4B6972696E4879706861504F53547631";
struct Slot { std::string type, ident, chunk; };
struct Fake
{
    int trackSends = 0, hardwareSends = 0, revision = 7;
    double mainSendOffset = 0;
    std::vector<Slot> slots;
    std::string unreadKey;
    int parallelSlot = -1;
    std::string parallelValue = "1";
    bool addOutputOnRead = false;
} fake;

std::string saved (const char* id)
{
    const auto state = std::string ("prefix<KirinHyphaState instance_id=\"") + id + "\"/>suffix";
    return juce::Base64::toBase64 (state.data(), state.size()).toStdString();
}
Slot plugin (const char* classId, const char* id)
{ return { "VST3", std::string ("Kirin Hypha.vst3<1{") + classId + "}", saved (id) }; }

int changes (void*) { return fake.revision; }
double trackInfo (void*, const char* key) { return std::strcmp (key, "C_MAINSEND_OFFS") == 0 ? fake.mainSendOffset : 0.0; }
int sends (void*, int category) { return category == 0 ? fake.trackSends : category == 1 ? fake.hardwareSends : 0; }
int count (void*) { return int (fake.slots.size()); }
bool named (void*, int slot, const char* key, char* out, int size)
{
    if (fake.unreadKey == key) return false;
    if (fake.addOutputOnRead) fake.hardwareSends = 1;
    const auto& s = fake.slots[std::size_t (slot)];
    const std::string value = std::strcmp (key, "fx_type") == 0 ? s.type
        : std::strcmp (key, "fx_ident") == 0 ? s.ident
        : std::strcmp (key, "parallel") == 0 ? (slot == fake.parallelSlot ? fake.parallelValue : "0")
        : std::strcmp (key, "vst_chunk") == 0 ? s.chunk : std::string();
    if (value.empty() || int (value.size()) + 2 > size) return false;
    std::memcpy (out, value.c_str(), value.size() + 1);
    return true;
}
const ReaperSoleWayApi api { changes, trackInfo, sends, count, named };
int track = 0;

bool onePress() { return reaperOnlyMainSend (api, &track) && reaperChainKeepsSound (api, &track, "pre-1"); }
void reset() { fake = {}; fake.slots = { plugin (preClass, "pre-1"), { "VST3", "EQ.vst3<2{AA}", "" }, plugin (postClass, "post-1") }; }
void expect (const char* wiring, bool one)
{
    const auto got = onePress();
    std::printf ("%-58s %s\n", wiring, got ? "1 press" : "2 presses");
    assert (got == one);
}
}

int main()
{
    reset(); expect ("PRE and POST on one track, main send only", true);

    // The reported hole: the route rule reads none of the sends, so this track still is route 1.
    reset(); fake.hardwareSends = 1;
    assert (reaperDirectMainSend (true, false, 1.0, 0.0));
    expect ("pre-fader hardware output on the track (fader down)", false);
    reset(); fake.trackSends = 1; expect ("send from the track to another track", false);
    reset(); fake.trackSends = -1; expect ("send count unreadable", false);
    reset(); fake.mainSendOffset = 2; expect ("main send moved to master channels 3/4", false);

    reset(); fake.slots.erase (fake.slots.begin()); expect ("PRE on another track (POST on its own)", false);
    reset(); fake.slots[0] = plugin (preClass, "pre-2"); expect ("another PRE on this track, not the chosen one", false);
    reset(); fake.slots.push_back (plugin (preClass, "pre-1")); expect ("the chosen PRE twice on this track", false);
    reset(); fake.slots[0].chunk.clear(); expect ("PRE saved state unreadable", false);
    reset(); fake.slots.pop_back(); expect ("POST missing from the serial chain", false);
    reset(); std::swap (fake.slots.front(), fake.slots.back()); expect ("POST before the chosen PRE", false);
    reset(); fake.slots.push_back (plugin (postClass, "post-2")); expect ("ambiguous POST", false);
    reset(); fake.unreadKey = "parallel"; expect ("serial routing unreadable", false);
    for (int slot : { 0, 1, 2 })
    {
        reset(); fake.parallelSlot = slot; expect ("parallel FX path", false);
        fake.parallelValue = "0?"; expect ("malformed routing flag", false);
        fake.parallelValue = "0"; expect ("serial FX path", true);
    }
    reset(); fake.unreadKey = "fx_type"; expect ("effect type unreadable", false);
    reset(); fake.unreadKey = "fx_ident"; expect ("effect identity unreadable", false);
    reset(); fake.slots[1] = { "Container", "Container", "" }; expect ("effect container", false);
    reset(); fake.slots[1].ident = "reainsert.vst.dylib<3"; expect ("ReaInsert (hardware insert)", false);
    reset(); fake.slots[1].ident = "reastream.vst.dylib<4"; expect ("ReaStream (audio sent by an effect)", false);
    reset(); fake.slots.clear(); expect ("no effects read on the track", false);
    reset(); assert (! reaperChainKeepsSound (api, &track, {})); assert (! reaperOnlyMainSend ({}, &track));

    // Wirings the route rule already keeps from a one press offer (folder child or parent, no main send).
    assert (! reaperDirectMainSend (true, true, 1.0, 0.0));
    assert (! reaperDirectMainSend (true, false, 1.0, 1.0));
    assert (! reaperDirectMainSend (true, false, 0.0, 0.0));
    // A track that only receives has no send of its own: it is read like any other.
    reset(); expect ("receives only, both Hyphas here", true);

    // Same revision, track and PRE. Missing readers invalidate a previous yes.
    ReaperSoleWayCache chain;
    const auto current = [] { return fake.revision == 7; };
    const auto verified = [&] (const ReaperSoleWayApi& reader)
    { return chain.check (reader, &track, "pre-1", 7, 3, 5, current); };
    assert (verified (api));
    auto missing = api;
    missing.named = nullptr;
    assert (! verified (missing));
    fake.unreadKey = "parallel";
    assert (! verified (api)); // losing the reader forced a new scan
    chain = {};
    reset();
    assert (verified (api));
    missing = api;
    missing.count = nullptr;
    assert (! verified (missing));
    assert (verified (api));
    fake.slots.pop_back();
    assert (! verified (api));
    reset();
    fake.addOutputOnRead = true;
    assert (! verified (api));
    reset();
    assert (verified (api));
    fake.revision = 8;
    assert (! verified (api));
    assert (! chain.check (api, &track, "pre-1", 7, 3, 5, [] { return false; }));
    // The device prepared again, or the pair was chosen again, with the same project revision:
    // the chain is read again, so a change the revision did not show cannot keep an earlier yes.
    for (const auto& [preparation, pair] : { std::pair<int, int> { 4, 5 }, std::pair<int, int> { 3, 6 } })
    {
        chain = {};
        reset();
        assert (chain.check (api, &track, "pre-1", 7, 3, 5, [] { return true; }));
        fake.slots[1].ident = "reainsert.vst.dylib<3";
        assert (chain.check (api, &track, "pre-1", 7, 3, 5, [] { return true; }));
        assert (! chain.check (api, &track, "pre-1", 7, preparation, pair, [] { return true; }));
    }
    return 0;
}
