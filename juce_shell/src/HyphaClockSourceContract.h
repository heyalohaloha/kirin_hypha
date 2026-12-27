#pragma once

namespace hypha::clock_source_contract
{
    // Only the Audio Unit v2 wrapper supplies Kirin's AU transport-provenance marker.
    // The common Processor.cpp is compiled once for both AU and VST3, so the plugin format must
    // be selected at runtime before this AU-only marker is read.
    constexpr bool audioUnitV2UsesRenderTimeline (bool usesHostTransportTimeline) noexcept
    {
        return ! usesHostTransportTimeline;
    }

    // PositionInfo alone does not say VST3 reported this block's transport. The wrapper names a
    // ProcessContext processed as realtime or prefetch (REAPER and Cubase ASIO-Guard play ordinary
    // tracks as prefetch); offline and a block without a context report nothing.
    constexpr bool useReportedTransport (bool reported, bool vst3, bool nativeVst3Transport) noexcept
    {
        return reported && (! vst3 || nativeVst3Transport);
    }

    // Reporting a stop is not proving one: only a realtime VST3 block witnesses it. The callback's
    // transport (0 unreported, 1 stopped, 2 playing) drops an unproven stop to unreported, so a
    // stopped measurement starts only from that witness or from the host's own API (REAPER).
    constexpr unsigned char provenTransport (unsigned char reported, bool stopUnproven) noexcept
    {
        return reported == 1 && stopUnproven ? 0 : reported;
    }

    constexpr bool notifyOrdinaryPostTransport (bool reported, bool nonRealtime, bool bypassed) noexcept
    {
        return reported && ! nonRealtime && ! bypassed;
    }
}
