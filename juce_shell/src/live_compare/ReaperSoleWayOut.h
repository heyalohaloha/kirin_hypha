#pragma once
#include "ReaperChainReader.h" // reaperIdentityNamesClass
#include <algorithm>
#include <cstring>
#include <vector>
#include "ReaperCandidateNames.h"

// One press is offered only when the test sound has no way out of REAPER except through
// this POST and the master. The user looks at nothing then, so every answer must be read
// and must match: anything unread, unknown or unusual means two presses, never an error.
// The caller has already required a root track that only feeds the master (route 1).
namespace hypha::live_compare
{
struct ReaperSoleWayApi
{
    int (*changes) (void*) = nullptr;                          // GetProjectStateChangeCount
    double (*trackInfo) (void*, const char*) = nullptr;        // GetMediaTrackInfo_Value
    int (*sends) (void*, int) = nullptr;                       // GetTrackNumSends
    int (*count) (void*) = nullptr;                            // TrackFX_GetCount
    bool (*named) (void*, int, const char*, char*, int) = nullptr; // TrackFX_GetNamedConfigParm
};

// Cheap enough to ask every time. Category 0 is sends to other tracks, 1 is hardware outputs.
// A main send moved off the first two master channels can reach an output the master
// Hypha never sees.
inline bool reaperOnlyMainSend (const ReaperSoleWayApi& api, void* track)
{
    return track != nullptr && api.sends != nullptr && api.trackInfo != nullptr
        && api.sends (track, 0) == 0 && api.sends (track, 1) == 0
        && api.trackInfo (track, "C_MAINSEND_OFFS") == 0.0;
}

// Reads every slot of this track, and the saved state of its Hypha PREs: ask only when the
// project has changed. Require a serial chain with the selected PRE before a unique POST.
// An FX running in parallel could bypass POST even on a track with no other sends.
inline bool reaperChainKeepsSound (const ReaperSoleWayApi& api, void* track, const juce::String& preId)
{
    if (track == nullptr || preId.isEmpty() || api.count == nullptr || api.named == nullptr) return false;
    const auto slots = api.count (track);
    if (slots <= 0 || slots > 256) return false;
    std::vector<char> buffer (262144);
    const auto read = [&] (int slot, const char* key, std::size_t size) -> juce::String
    {
        std::fill (buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t> (size), '\x7f');
        if (! api.named (track, slot, key, buffer.data(), static_cast<int> (size))) return {};
        const auto limit = buffer.begin() + static_cast<std::ptrdiff_t> (size);
        const auto end = std::find (buffer.begin(), limit, '\0');
        if (end == limit || end + 1 == limit) return {}; // cut short
        return juce::String::fromUTF8 (buffer.data(), static_cast<int> (end - buffer.begin()));
    };
    int pre = -1, post = -1, chunks = 12;
    for (int slot = 0; slot < slots; ++slot)
    {
        const auto type = read (slot, "fx_type", 1024);
        if (type.isEmpty() || type == "Container" || type == "ReWire") return false; // unread or routes on its own
        const auto identity = read (slot, "fx_ident", 4096);
        if (identity.isEmpty() || identity.containsIgnoreCase ("reainsert")
            || identity.containsIgnoreCase ("reastream")) return false;
        std::uint32_t parallel = 0;
        if (! reaperUnsigned (read (slot, "parallel", 32).toStdString(), parallel) || parallel != 0) return false;
        if (type != "VST3") continue;
        const auto name = identity.toStdString();
        if (reaperIdentityNamesClass (name, "4B6972696E4879706861504F53547631"))
        {
            if (post >= 0) return false;
            post = slot;
            continue;
        }
        if (! reaperIdentityNamesClass (name, "4B6972696E4879706861505245763031")) continue;
        if (chunks-- <= 0) return false;
        const auto id = candidateIdentityFromChunk (read (slot, "vst_chunk", buffer.size()));
        if (id.isEmpty()) return false;
        if (id != preId) continue;
        if (pre >= 0) return false;
        pre = slot;
    }
    return pre >= 0 && post > pre && api.count (track) == slots;
}

// Only the expensive saved-state scan belongs to the project revision. Verify
// the live route and its readers even on a cache hit, before reporting one exit.
struct ReaperSoleWayCache
{
    std::uint64_t version = 0;
    void* owner = nullptr;
    juce::String selected;
    int slots = 0;
    bool keeps = false;
    std::uint64_t prepared = 0, paired = 0; // the device preparation and the pair the answer was read for

    template <class SameRoute>
    bool check (const ReaperSoleWayApi& api, void* track, const juce::String& preId,
                std::uint64_t topology, std::uint64_t preparation, std::uint64_t pair, SameRoute sameRoute)
    {
        const auto invalidate = [&] { *this = {}; return false; };
        if (! topology || preId.isEmpty() || ! api.named || ! api.count
            || ! reaperOnlyMainSend (api, track)) return invalidate();
        const int count = api.count (track);
        if (count <= 0 || count > 256) return invalidate();
        const bool reuse = version == topology && owner == track && selected == preId
            && prepared == preparation && paired == pair;
        if (reuse && slots != count) return invalidate();
        const bool serial = reuse ? keeps : reaperChainKeepsSound (api, track, preId);
        if (api.count (track) != count || ! reaperOnlyMainSend (api, track) || ! sameRoute())
            return invalidate();
        if (! reuse) *this = { topology, track, preId, count, serial, preparation, pair };
        return serial;
    }
};
}
