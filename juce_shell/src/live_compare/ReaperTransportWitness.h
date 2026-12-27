#pragma once
#include <atomic>
#include <cstdint>
#include <thread>

namespace hypha::live_compare
{
// REAPER's own play state (GetPlayStateEx: &1 playing, &2 paused, &4 recording) for the
// project this FX is in. REAPER can leave the VST3 ProcessContext unreported while stopped,
// and a "stopped" context can be one block behind, so the audio callback asks REAPER itself
// in every block. No value is stored, so none can be old.
// Paused is neither stopped nor playing: no measurement starts, and no playing time passes.
enum class ReaperTransport : std::uint8_t { unknown = 0, stopped = 1, running = 2, paused = 3 };

inline ReaperTransport reaperTransportFromState (int state) noexcept
{
    return state == 0 ? ReaperTransport::stopped
        : state < 0 || state > 7 ? ReaperTransport::unknown
        : (state & 2) != 0 ? ReaperTransport::paused : ReaperTransport::running;
}

// REAPER's two read calls, resolved and checked off the audio thread. Cockos documents its
// host functions as callable "from any context in any thread" (sdk/vst/vst_ext.php).
struct ReaperTransportSource
{
    void* host = nullptr;
    void* (*parentProject) (void* host) = nullptr;
    int (*playState) (void* project) = nullptr;
};

// One control-side writer binds the FX's own parent project to the current preparation.
// The audio callback answers only for that pair: after a reprepare, or when
// REAPER names another parent, the state is unknown until the writer binds again.
// Wait-free on the audio thread; only the writer ever waits.
class ReaperTransportWitness
{
public:
    std::uint64_t generation() const noexcept { return current.load(); } // writer: take before reading
    void invalidate() noexcept { current.fetch_add (1); }               // any thread: a new generation

    void bind (const ReaperTransportSource& next, void* nextProject, std::uint64_t observed) noexcept
    {
        if (bound.load() == observed && project == nextProject && source.host == next.host
            && source.parentProject == next.parentProject && source.playState == next.playState)
            return; // unchanged: never leave a gap in a running measurement
        unbind();
        source = next;
        project = nextProject;
        bound.store (observed);
    }
    // Returns once no callback can still be inside the old host or project.
    void unbind() noexcept
    {
        bound.store (0);
        while (readers.load() != 0) std::this_thread::yield();
    }
    ReaperTransport read (const void** readProject = nullptr) noexcept
    {
        readers.fetch_add (1);
        auto result = ReaperTransport::unknown;
        const auto generationBound = bound.load();
        if (generationBound != 0 && generationBound == current.load()
            && source.parentProject (source.host) == project)
        {
            result = reaperTransportFromState (source.playState (project));
            if (readProject != nullptr) *readProject = project;
        }
        readers.fetch_sub (1);
        return result;
    }
private:
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> current { 1 }, bound { 0 }, readers { 0 };
    ReaperTransportSource source; // written only while no reader is inside
    void* project = nullptr;
};

// The SIGNAL callback's transport: 0 unreported, 1 stopped, 2 playing, 3 neither: paused by
// REAPER, or REAPER has stopped while the context still says playing. Only 1 may start a
// measurement and only 2 counts toward the output's return after 4 s of playing. A native
// report is kept otherwise. Without one, REAPER's stop is evidence only if the unverified
// context does not claim playback or recording either.
constexpr std::uint8_t signalTransport (std::uint8_t reported, bool contextPlaying, bool contextRecording,
                                        ReaperTransport host) noexcept
{
    // REAPER's own playback or recording wins over a context that still says stopped.
    if (host == ReaperTransport::running) return 2;
    if (host == ReaperTransport::paused) return 3;
    if (host == ReaperTransport::stopped && reported == 2) return 3;
    if (reported != 0) return reported;
    return host == ReaperTransport::stopped && ! contextPlaying && ! contextRecording ? 1 : 0;
}
}
