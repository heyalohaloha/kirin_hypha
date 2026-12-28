// Private WASAPI packet writer included inside PostAppWinCapture.cpp.
#pragma once
struct Stream
{
    RefOutput& route;
    const std::uint64_t epoch, hostGeneration;
    RefOutput::Format format {};
    LARGE_INTEGER frequency {};
    std::uint64_t sequence {};
    WinAppPacketContinuity continuity;
    std::uint64_t streamFrame {}; // contiguous frame count from the first packet
    std::array<std::uint8_t, wire::headerBytes + wire::maxBodyBytes> bytes {};
    ~Stream() { if (route.armedForIngress (epoch)) route.stop(); SecureZeroMemory (bytes.data(), bytes.size()); }

    bool arm (std::uint32_t rate, const std::atomic<bool>& cancelled)
    {
        GUID id {};
        if (epoch == 0 || epoch > UINT32_MAX || FAILED (CoCreateGuid (&id))
            || ! QueryPerformanceFrequency (&frequency) || frequency.QuadPart <= 0) return false;
        std::memcpy (&format.id.sessionLow, &id, 8);
        std::memcpy (&format.id.sessionHigh, id.Data4, 8);
        format.id.generation = static_cast<std::uint32_t> (epoch);
        format.id.formatGeneration = 1;
        format.rateHz = rate;
        format.clockDomain = 1; // QPC mapped to the same steady clock as POST.
        format.layout = wire::Layout::stereoLR;
        format.maximumAgeNs = WinAppPacketContinuity::ageLimit100ns * 100u;
        format.resumeAfterStall = true; // the reader also drains PCM retired by the producer
        // A Windows 1 ms sleep may occupy an entire scheduler quantum. Try
        // the real reader fence immediately and use elapsed time, not 100 wakes.
        return waitForWinAppReader ([]{return GetTickCount64();},
            [&]{return cancelled.load();},
            [&]{return route.readerFenced() && route.armQuiescent (format, epoch, true, hostGeneration);},
            []{Sleep (1);});
    }

    WinAppPacketResult submit (const BYTE* data, UINT32 frames, DWORD flags, UINT64 position, UINT64 qpc, float& factor) noexcept
    {
        using Result = WinAppPacketResult;
        const auto stamp = route.beginIngress();
        const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        LARGE_INTEGER ticks {};
        // Read our clock first: a stop before the counter below can only make
        // this sound look older, never newer than it is.
        const auto now = live_compare::callbackWallNanos();
        const bool hasPacket = (silent || data != nullptr) && frames != 0
            && QueryPerformanceCounter (&ticks) && ticks.QuadPart > 0 && frequency.QuadPart > 0;
        const auto tick100ns = hasPacket ? static_cast<std::uint64_t> (
            static_cast<long double> (ticks.QuadPart) * 10000000.0L / frequency.QuadPart) : 0;
        const auto decision = continuity.evaluate (now, qpc, tick100ns, hasPacket,
            (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0,
            (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0);
        if (decision.result == Result::dropped)
            return route.discardBufferedAfterSourceGap (epoch) ? Result::dropped : Result::ended;
        if (decision.result == Result::ended)
        {
            if (decision.end == WinAppPacketEnd::timeout) route.expireFrame();
            return Result::ended;
        }
        const auto elapsed = (tick100ns - qpc) * 100u;
        // Loopback's device position can stay at zero; count only delivered
        // frames. Dropped packets never advance sequence or streamFrame.
        factor = silent ? 1.f : win_direct::safePacketFactor (data, frames, factor);
        if (sequence == 0) streamFrame = position;
        bool dropped = false;
        for (UINT32 offset = 0; offset < frames;)
        {
            const auto count = (std::min) (wire::maxFrames, frames - offset);
            const auto body = static_cast<std::uint32_t> (wire::audioHeaderBytes + count * 8u);
            const auto total = wire::headerBytes + body;
            if (! route.armedForIngress (epoch)
                || ! wire::writeEnvelope (bytes.data(), total, wire::Kind::audio, format.id, body)) return Result::ended;
            auto* p = bytes.data() + wire::headerBytes;
            wire::store64 (p, ++sequence);
            wire::store64 (p + 8, streamFrame + offset);
            wire::store64 (p + 16, now - elapsed + 1000000000ull * offset / format.rateHz);
            wire::store32 (p + 24, count);
            wire::store32 (p + 28, format.rateHz);
            wire::store32 (p + 32, count * 8u);
            wire::store32 (p + 36, format.clockDomain);
            p[40] = static_cast<std::uint8_t> (format.layout);
            p[41] = wire::timestampValid;
            p[42] = wire::pcmFloat32;
            auto* pcm = p + wire::audioHeaderBytes;
            if (silent) std::memset (pcm, 0, count * 8u);
            else if (! win_direct::correct (pcm, data + static_cast<size_t> (offset) * 8u, count, factor))
                return Result::ended;
            const auto submitted = live_compare::callbackWallNanos();
            if (! (sequence == 1 ? route.inputFirstApprovedProductFrame (epoch, bytes.data(), total, submitted, stamp)
                                 : route.input (bytes.data(), total, submitted, stamp))) return Result::ended;
            dropped |= route.lastInputWasLate();
            offset += count;
        }
        streamFrame += frames;
        const auto result = continuity.finishSubmission (dropped ? live_compare::callbackWallNanos() : now, dropped);
        if (result == Result::ended) route.expireFrame();
        return result;
    }
};
