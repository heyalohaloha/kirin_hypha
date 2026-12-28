#pragma once

#include "../HyphaAppCompareWire.h"
#include "../HyphaHighQualitySrcKernel.h"
#include <numeric>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hypha::app_compare
{
// Worker-owned only (never the audio thread). The Mac helper captures the
// chosen app at its output device's rate; a DAW at another rate (44.1 vs 48
// kHz) used to discard every block, so APP never reached 100%. This converts
// each admitted helper packet to the host rate with a windowed-sinc filter and
// re-emits it as a wire packet with its own sequence and frame numbering, so
// the receiver keeps every sequence, continuity, freshness and finite check.
// The same rate passes the helper's packet through unchanged.
class PostAppRateConverter
{
public:
    int lookAheadFrames() const noexcept { return halfTaps; }
    static constexpr double pi = 3.14159265358979323846;

    static constexpr bool supportedRate (std::uint32_t hz) noexcept
    {
        return hz == 44100 || hz == 48000 || hz == 96000;
    }

    // Allocates; call on the worker before the receiver is armed.
    bool configure (std::uint32_t sourceHz, std::uint32_t targetHz, int channelCount) noexcept
    {
        release();
        try { return build (sourceHz, targetHz, channelCount); }
        catch (...) { release(); return false; }
    }

    bool passThrough() const noexcept { return active && source == target; }
    bool converting() const noexcept { return active && source != target; }
    std::uint32_t targetRate() const noexcept { return target; }
    std::uint32_t sourceRate() const noexcept { return source; }
    std::uint64_t outputTimestamp() const noexcept { return lastSentNs; }
    bool deadlineRejected() const noexcept { return expired; }
    // Only a started stream, never a first block or one from the future.
    bool lateAfterStart() const noexcept { return expired && late && started; }
    // After a stall: this packet and all held input are dropped unheard. The
    // receiver's numbering goes on; the filter starts again on the next packet.
    void skipLate (const kirin::app_compare::wire::Audio& in) noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        held = halfTaps - 1; base = 0; produced = 0; segmentCount = 0;
        inSequence = in.sequence; inNextFrame = in.firstFrame + in.frames;
        expired = late = false;
    }
    // Worker-owned: discard the retired comparison's audio and packet scratch.
    void release() noexcept
    {
        active = false;
        const auto wipeFloats = [](std::vector<float>& buffer) noexcept
        {
            volatile float* bytes = buffer.data();
            for (std::size_t i = 0; i < buffer.size(); ++i) bytes[i] = 0.0f;
        };
        wipeFloats(history);
        wipeFloats(out);
        volatile std::uint8_t* bytes = packet.data();
        for (std::size_t i = 0; i < packet.size(); ++i) bytes[i] = 0;
        reset();
    }

private:
    bool build (std::uint32_t sourceHz, std::uint32_t targetHz, int channelCount)
    {
        namespace wire = kirin::app_compare::wire;
        if (! supportedRate (sourceHz) || ! supportedRate (targetHz) || channelCount < 1 || channelCount > 2)
            return false;
        source = sourceHz; target = targetHz; channels = channelCount;
        const double ratio=double(source)/target;
        halfTaps=high_quality_src::halfTaps(ratio,48);
        taps=2*halfTaps;
        table.prepare(source, static_cast<int>(target), halfTaps);
        if (table.denominator == 0 || table.table.empty()) return false; // supported exact phases must fit
        historyFrames=wire::maxFrames*2u+static_cast<std::size_t>(taps)*2u;
        history.assign (historyFrames * static_cast<std::size_t> (channels), 0.0f);
        out.assign (static_cast<std::size_t> (wire::maxFrames) * 2u, 0.0f);
        packet.assign (wire::headerBytes + wire::audioHeaderBytes + wire::maxPcmBytes, 0);
        reset();
        active = true;
        return true;
    }

public:

    // A new admission or a restarted receiver starts a new numbered stream.
    void reset() noexcept
    {
        std::fill (history.begin(), history.end(), 0.0f);
        held = halfTaps - 1; // leading zeros: the first output sits on input 0
        base = 0; produced = 0; inSequence = 0; inNextFrame = 0;
        outSequence = 0; outFrame = 0; started = false; selectionSeen = 0;
        segmentCount = 0; lastSentNs = 0; expired = late = false;
    }

    // Converts one decoded, already admitted helper packet. Emit receives each
    // complete wire packet (bytes, size) and returns false to stop. A source
    // sequence or frame break is never smoothed over: it returns false. The
    // helper's own packet is judged like the receiver would judge it (first
    // sequence 1, not old, not from the future, finite) before any of its audio
    // enters the history, and every packet it yields is timed before the first
    // goes out, so one block is accepted or refused whole. "selection" counts the
    // receiver's discards of what it held: a change drops the old look-back. Each
    // held packet keeps its own capture time: held audio older than the receiver's
    // age limit becomes silence before it is used, and every output is timed from
    // the packet its input came from, never from a newer one (v392l, v392m).
    template <typename Emit>
    bool push (const kirin::app_compare::wire::Audio& in, std::uint64_t nowNs, std::uint64_t maxAgeNs,
               std::uint64_t selection, Emit&& emit) noexcept
    {
        namespace wire = kirin::app_compare::wire;
        expired = late = false;
        if (! converting() || in.rateHz != source || in.hasGap || ! in.captureTimeValid
            || (in.layout == wire::Layout::mono ? 1 : 2) != channels
            || in.frames == 0 || in.frames > wire::maxFrames)
            return false;
        if (started ? (in.sequence != inSequence + 1 || in.firstFrame != inNextFrame) : in.sequence != 1)
            return false;
        if (static_cast<std::size_t> (held) + in.frames > historyFrames)
            return false;
        for (std::uint32_t i = 0; i < in.frames * static_cast<std::uint32_t> (channels); ++i)
            if ((wire::load32 (in.pcm + static_cast<std::size_t> (i) * 4u) & 0x7fffffffu) > wire::largestSampleBits)
                return false;
        if (nowNs < in.captureNs || nowNs - in.captureNs > maxAgeNs) return rejectDeadline (nowNs > in.captureNs);
        // A DAW choice or a new measurement discards what the receiver held;
        // the filter's look-back must not carry that audio into new output.
        if (started && (selection != selectionSeen || segmentCount == maxSegments))
            silenceHeldBefore (held);
        selectionSeen = selection;
        started = true;
        inSequence = in.sequence; inNextFrame = in.firstFrame + in.frames;
        // Input index (in this stream) of the packet's first frame and its own time.
        segments[static_cast<std::size_t> (segmentCount++)] = { static_cast<std::int64_t> (base) + held - (halfTaps - 1),
                                                               in.captureNs };
        for (std::uint32_t f = 0; f < in.frames; ++f)
            for (int c = 0; c < channels; ++c)
            {
                const auto bits = wire::load32 (in.pcm + (static_cast<std::size_t> (f) * channels + c) * 4u);
                float v; std::memcpy (&v, &bits, sizeof (v));
                history[static_cast<std::size_t> ((held + static_cast<int> (f)) * channels + c)] = v;
            }
        held += static_cast<int> (in.frames);
        // Capture clocks can overlap. Silence expired segments independently.
        for (int i = 0; i + 1 < segmentCount; ++i)
        {
            auto& seg = segments[i];
            if (! seg.live || (seg.captureNs <= nowNs && nowNs - seg.captureNs <= maxAgeNs)) continue;
            std::fill (history.begin() + std::max<std::int64_t> (0, positionOf (seg.start)) * channels,
                       history.begin() + positionOf (segments[i + 1].start) * channels, 0.f);
            seg.live = false;
        }
        // Output k is ready when its whole window has arrived: floor(k * source / target)
        // <= base + held - taps. Check every packet before emitting the first.
        const auto limit = static_cast<std::int64_t> (base) + held - taps;
        if (limit >= 0)
        {
            const auto end = (static_cast<std::uint64_t> (limit + 1) * target - 1) / source + 1;
            // Every packet this block yields, at the integer time send() writes, judged
            // as the receiver judges it, and later than the packet before it.
            std::uint64_t previous = lastSentNs;
            for (auto k = produced; k < end; k += wire::maxFrames)
            {
                const auto count = std::min<std::uint64_t> (wire::maxFrames, end - k);
                const auto capture = oldestInput (k, count);
                const auto latest = newestInput (k, count);
                const auto ns = outputTimeNs (k, previous);
                if (! ns || ns > nowNs || ! capture || capture > nowNs
                    || ! latest || latest > nowNs || nowNs - capture > maxAgeNs)
                    return rejectDeadline (ns && ns <= nowNs && capture && capture <= nowNs
                                          && latest && latest <= nowNs);
                previous = ns;
            }
        }
        std::uint32_t count = 0;
        std::uint64_t firstOutput = produced;
        while (true)
        {
            // Output k reads input around k * source / target (stream index).
            const auto num = produced * source;
            const auto whole = num / target;
            const auto local = static_cast<std::int64_t> (whole) - static_cast<std::int64_t> (base);
            if (local < 0 || local + taps > held) break; // the whole window must have arrived
            const auto remainder=num%target;
            const double* weights=table.at(remainder,double(remainder)/target,nullptr);
            for (int c=0;c<channels;++c)
            {
                double acc=0.0;
                for(int t=0;t<taps;++t)
                    acc+=weights[t]*history[static_cast<std::size_t>((local+t)*channels+c)];
                out[static_cast<std::size_t>(count*static_cast<std::uint32_t>(channels)+static_cast<std::uint32_t>(c))]=static_cast<float>(acc);
            }
            ++produced; ++count;
            if (count == wire::maxFrames)
            {
                if (! send (in, firstOutput, count, emit)) return false;
                firstOutput = produced; count = 0;
            }
        }
        if (count && ! send (in, firstOutput, count, emit)) return false;
        // Keep only the filter's look-back; the rest of the history is spent.
        const auto keepFrom = static_cast<std::int64_t> ((produced * source) / target) - static_cast<std::int64_t> (base);
        const int drop = static_cast<int> (std::max<std::int64_t> (0, std::min<std::int64_t> (keepFrom, held)));
        if (drop > 0)
        {
            std::memmove (history.data(), history.data() + static_cast<std::size_t> (drop * channels),
                          static_cast<std::size_t> ((held - drop) * channels) * sizeof (float));
            held -= drop; base += static_cast<std::uint64_t> (drop);
        }
        // Forget the times of packets whose frames all left the history.
        int spent = 0;
        while (spent < segmentCount - 1 && positionOf (segments[static_cast<std::size_t> (spent + 1)].start) <= 0)
            ++spent;
        dropSegments (spent);
        return true;
    }

private:
    std::size_t historyFrames=0;
    int halfTaps=0,taps=0;
    static constexpr double maxTimeNs = 9.0e18; // well inside uint64_t
    // The first input index (in this stream) of each held packet and its capture time.
    struct Segment { std::int64_t start; std::uint64_t captureNs; bool live = true; };
    static constexpr int maxSegments = 2048; // max supported 96k/44.1k window, even 1-frame packets
    std::array<Segment, maxSegments> segments {};
    int segmentCount = 0;
    std::uint64_t lastSentNs = 0, selectionSeen = 0;
    std::uint32_t source = 0, target = 0;
    int channels = 0, held = 0;
    bool active = false, started = false, expired = false, late = false;
    bool rejectDeadline (bool onlyLate) noexcept { expired = true; late = onlyLate; return false; }
    std::uint64_t base = 0, produced = 0, inSequence = 0, inNextFrame = 0;
    std::uint64_t outSequence = 0, outFrame = 0;
    high_quality_src::PhaseTable table;
    std::vector<float> history, out;
    std::vector<std::uint8_t> packet;

    // History position of an input index; the history starts halfTaps - 1 before base.
    std::int64_t positionOf (std::int64_t index) const noexcept
    {
        return index - static_cast<std::int64_t> (base) + (halfTaps - 1);
    }

    // Silence held audio before a history position, and the times of the first "packets".
    void silenceHeldBefore (std::int64_t position, int packets = -1) noexcept
    {
        const auto end = std::clamp<std::int64_t> (position, 0, held);
        std::fill (history.begin(), history.begin() + static_cast<std::ptrdiff_t> (end * channels), 0.0f);
        dropSegments (packets < 0 ? segmentCount : packets);
    }

    void dropSegments (int count) noexcept
    {
        if (count <= 0) return;
        std::move (segments.begin() + count, segments.begin() + segmentCount, segments.begin());
        segmentCount -= count;
    }

    // Union of all filter windows in this packet, inclusive on both sides.
    // Only the live part of each overlapping segment contributes to freshness.
    std::uint64_t oldestInput (std::uint64_t k, std::uint64_t count) const noexcept
    {
        const auto lo = static_cast<std::int64_t> (k * source / target) - (halfTaps - 1);
        const auto hi = static_cast<std::int64_t> ((k + count - 1) * source / target) + halfTaps;
        std::uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < segmentCount; ++i)
        {
            const auto& seg = segments[i];
            if (seg.start > hi) break;
            if (! seg.live || (i + 1 < segmentCount && segments[i + 1].start <= lo)) continue;
            const auto offset = static_cast<std::uint64_t> (std::max (lo, seg.start) - seg.start);
            oldest = std::min (oldest, seg.captureNs + offset * 1000000000u / source);
        }
        return oldest;
    }

    // A larger look-ahead can emit fewer packets. Still judge the latest
    // actual input in every output packet, not only the packet's first timestamp.
    std::uint64_t newestInput(std::uint64_t k, std::uint64_t count) const noexcept
    {
        const auto lo=static_cast<std::int64_t>(k*source/target)-(halfTaps-1);
        const auto hi=static_cast<std::int64_t>((k+count-1)*source/target)+halfTaps;
        std::uint64_t newest=0;
        for(int i=0;i<segmentCount;++i){
            const auto& seg=segments[i];
            if(seg.start>hi)break;
            const auto end=i+1<segmentCount?segments[i+1].start:
                static_cast<std::int64_t>(base)+held-(halfTaps-1);
            if(!seg.live||end<=lo)continue;
            const auto last=std::min(hi,end-1);
            if(last<seg.start)continue;
            const auto offset=static_cast<std::uint64_t>(last-seg.start);
            newest=std::max(newest,seg.captureNs+offset*1000000000u/source);
        }
        return newest;
    }

    // Packet order is independent of freshness. Missing look-back is padding.
    std::uint64_t outputTimeNs (std::uint64_t k, std::uint64_t previous) const noexcept
    {
        const auto inputPos = static_cast<double> (k) * source / target;
        int i = segmentCount - 1;
        while (i > 0 && segments[i].start > inputPos) --i;
        while (! segments[i].live) ++i; // newest input is always live
        const auto& s = segments[i];
        const auto at = s.captureNs + std::max (0.0, inputPos - s.start) * 1.0e9 / source;
        if (! (at > 0 && at < maxTimeNs)) return 0;
        return std::max (previous + 1, static_cast<std::uint64_t> (at));
    }

    template <typename Emit>
    bool send (const kirin::app_compare::wire::Audio& in, std::uint64_t firstOutput, std::uint32_t count, Emit& emit)
    {
        namespace wire = kirin::app_compare::wire;
        const auto pcmBytes = count * static_cast<std::uint32_t> (channels) * 4u;
        const auto body = static_cast<std::uint32_t> (wire::audioHeaderBytes) + pcmBytes;
        const auto size = wire::headerBytes + body;
        if (! wire::writeEnvelope (packet.data(), size, wire::Kind::audio, in.identity, body)) return false;
        lastSentNs = outputTimeNs (firstOutput, lastSentNs);
        auto* p = packet.data() + wire::headerBytes;
        wire::store64 (p, ++outSequence); wire::store64 (p + 8, outFrame);
        wire::store64 (p + 16, oldestInput (firstOutput, count));
        wire::store32 (p + 24, count); wire::store32 (p + 28, target);
        wire::store32 (p + 32, pcmBytes); wire::store32 (p + 36, in.clockDomain);
        p[40] = static_cast<std::uint8_t> (in.layout); p[41] = wire::timestampValid;
        p[42] = wire::pcmFloat32; p[43] = 0; wire::store32 (p + 44, 0);
        for (std::uint32_t i = 0; i < count * static_cast<std::uint32_t> (channels); ++i)
        {
            std::uint32_t bits; std::memcpy (&bits, &out[i], sizeof (bits));
            wire::store32 (p + wire::audioHeaderBytes + i * 4u, bits);
        }
        outFrame += count;
        return emit (packet.data(), size);
    }
};
}
