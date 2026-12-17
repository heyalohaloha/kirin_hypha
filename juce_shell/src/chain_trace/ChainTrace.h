#pragma once
#include "ReferenceVersionTrace.h"
#include "../HostProcessClock.h"
#include "../live_compare/LiveCompareSession.h"
#include "../live_compare/CallbackWallClock.h"
#include <array>
#include <atomic>
#include <cstring>
#include <memory>

namespace hypha::chain_trace
{
constexpr int maximumFrames = 8192;
// Two 128-block preroll/start bursts plus 16 slots of writer headroom (under 36 MiB).
// allocated/touched once off RT, and absent unless tracing is explicitly enabled.
constexpr std::size_t queueBlocks = 272;
// Diagnostic observations only. Never consumed by the alignment, meter, Record or output path.
struct Row
{
    std::uint64_t serial = 0, localFrames = 0, entryNanos = 0, exitNanos = 0, reset = 0;
    std::uint64_t selectionCommand = 0, selectionReadNanos = 0, selectionAcceptedNanos = 0;
    double rate = 0;
    int role = 0, wrapper = 0, frames = 0, channels = 0, precisionBits = 32;
    bool bypassed = false, offline = false, wallGap = false, outputTaken = false;
    bool blockSeen = false, timingSeen = false, renderSeen = false, feed = false;
    bool active = false, selected = false, blind = false, contentHeld = false;
    bool selectionSeen = false, selectionAccepted = false;
    float preGain = 1, postGain = 1;
    int fixtureDelay = -1, fixtureReported = -1;
    std::uint64_t fixtureGeneration = 0;
    VersionTraceRow referenceV;
    HostProcessClock host;
    live_compare::BlockClock block;
    live_compare::TimingSnapshot peer;
    live_compare::TimingEvidence timing;
    live_compare::Decision decision;
    live_compare::RenderReport render;
    // Planar input L/R, then actual output L/R. Unused channels are never written to disk.
    std::array<std::array<float, maximumFrames>, 4> pcm {}; // Non-RT construction touches every page.
};

// The high command bits identify the explicit selection. Reading and accepting are separate
// observations: output availability and the current ring are checked between them.
inline void observeNamedSelection (Row& row, std::uint64_t command) noexcept
{
    row.selectionSeen = true;
    row.selectionCommand = command;
    row.selectionReadNanos = live_compare::callbackWallNanos();
}
inline void acceptNamedSelection (Row& row, bool eligible) noexcept
{
    row.selectionAccepted = eligible && (row.selectionCommand & 2u) == 0 && (row.selectionCommand >> 32) != 0;
    row.selectionAcceptedNanos = row.selectionAccepted ? live_compare::callbackWallNanos() : 0;
}

// One serialised host callback producer, one private IO worker. Host callbacks may migrate
// threads but must not overlap for an instance (the processor itself has the same contract).
// A slot cannot be read until publish, or reused until pop. Full/oversize drops a WHOLE callback.
template<std::size_t Capacity = queueBlocks>
class Queue
{
public:
    Row* begin (int frames, int channels) noexcept
    {
        if (frames <= 0 || frames > maximumFrames || channels < 1 || channels > 2
            || write - read.load (std::memory_order_acquire) >= Capacity) return nullptr;
        return &rows[write % Capacity];
    }
    void publish() noexcept { published.store (++write, std::memory_order_release); }
    const Row* front() const noexcept
    {
        const auto index = read.load (std::memory_order_relaxed);
        return index == published.load (std::memory_order_acquire) ? nullptr : &rows[index % Capacity];
    }
    void pop() noexcept { read.fetch_add (1, std::memory_order_release); }
private:
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert (Capacity * sizeof (Row) <= 36u * 1024u * 1024u);
    std::array<Row, Capacity> rows;
    std::uint64_t write = 0;
    std::atomic<std::uint64_t> read { 0 }, published { 0 };
};
}
