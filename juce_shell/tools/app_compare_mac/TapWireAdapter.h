#pragma once
#include "SelectedProcessTap.h"
#include "../../src/HyphaAppCompareWire.h"
#include <cmath>
#include <cstring>
#include <limits>

namespace hypha::app_compare::mac
{
namespace wire = kirin::app_compare::wire;

// One owner, one callback source; the caller provides bounded reusable memory.
// Publish the returned length only via a producer slot whose receiver has the
// matching live identity. No transport, ownership permission, or audible ACK.
struct TapWireAdapter
{
    wire::Identity identity{};
    std::uint32_t clockDomain{}, tickNumerator{}, tickDenominator{};
    std::uint64_t sequence{1}, frameIndex{}, lastCaptureNs{};
    Format format{};
    bool invalid{};

    static constexpr auto maxPacketBytes =
        wire::headerBytes + wire::audioHeaderBytes + wire::maxFrames * 2u * sizeof(float);

    // The caller retains the reusable scratch; invalidation must erase any previously
    // encoded packet from that same scratch before returning a refused result.
    void stop(std::uint8_t* output, std::size_t capacity) noexcept
    {
        invalid = true;
        volatile std::uint8_t* bytes = output;
        if (bytes)
            for (std::size_t i = 0; i < capacity && i < maxPacketBytes; ++i)
                bytes[i] = 0;
    }

    std::size_t encode(const TapBlock& block, std::uint8_t* output, std::size_t capacity) noexcept
    {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        constexpr auto max = std::numeric_limits<std::uint64_t>::max();
        if (invalid || !block.interleaved || !output || !clockDomain || !tickNumerator || !tickDenominator
            || block.generation != identity.generation || !block.captureHostTicks
            || !supported(block.format) || !block.frames || block.frames > wire::maxFrames
            || sequence == max || frameIndex > max - block.frames
            || (sequence > 1 && (format.rate != block.format.rate || format.channels != block.format.channels)))
        {
            stop(output, capacity); return 0;
        }

        const auto quotient = block.captureHostTicks / tickDenominator;
        const auto remainder = block.captureHostTicks % tickDenominator;
        const auto extra = remainder * tickNumerator / tickDenominator;
        if (quotient > (max - extra) / tickNumerator)
        {
            stop(output, capacity); return 0;
        }
        const auto ns = quotient * tickNumerator + extra;
        const auto samples = block.frames * block.format.channels;
        const auto pcmBytes = samples * 4u;
        const auto body = static_cast<std::uint32_t>(wire::audioHeaderBytes + pcmBytes);
        const auto packet = wire::headerBytes + body;
        if (!ns || (sequence > 1 && ns <= lastCaptureNs) || packet > capacity
            || !wire::writeEnvelope(output, packet, wire::Kind::audio, identity, body))
        {
            stop(output, capacity); return 0;
        }
        auto* audio = output + wire::headerBytes;
        wire::store64(audio, sequence); wire::store64(audio + 8, frameIndex);
        wire::store64(audio + 16, ns); wire::store32(audio + 24, block.frames);
        wire::store32(audio + 28, block.format.rate); wire::store32(audio + 32, pcmBytes);
        wire::store32(audio + 36, clockDomain);
        audio[40] = static_cast<std::uint8_t>(block.format.channels == 1 ? wire::Layout::mono : wire::Layout::stereoLR);
        audio[41] = wire::timestampValid; audio[42] = wire::pcmFloat32; audio[43] = 0;
        wire::store32(audio + 44, 0);
        auto* pcm = audio + wire::audioHeaderBytes;
        for (std::uint32_t i = 0; i < samples; ++i)
        {
            const auto sample = block.interleaved[i];
            if (!std::isfinite(sample))
            {
                stop(output, capacity); return 0;
            }
            std::uint32_t bits{};
            std::memcpy(&bits, &sample, sizeof(bits));
            wire::store32(pcm + i * 4, bits);
        }
        ++sequence; frameIndex += block.frames; lastCaptureNs = ns; format = block.format;
        return packet;
    }
};
}
