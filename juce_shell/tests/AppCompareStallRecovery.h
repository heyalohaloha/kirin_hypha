// Included by PostAppRateConverterTest.cpp. A busy Mac holds the helper, the
// socket or this worker for longer than the 200 ms age limit. That sound is
// never heard, and it does not end the comparison: the next fresh block does.
bool stalledIngressResumes()
{
    const app::PostHelperHello hello {app::PostHelperHelloKind::offer, epoch, identity.sessionLow, identity.sessionHigh};
    constexpr auto consent = app::PostHelperRefCommands::CaptureAdmission::userPermitted;
    using Result = app::PostHelperAudioResult;
    for (const std::uint32_t source : {44100u, 48000u}) // converted, and direct at the DAW rate
        for (const bool resume : {true, false})
        {
            const app::RefOutput::Format admitted {identity, source, 1, stereo, maxAge, resume};
            app::RefOutput route; PostAppRateConverter rate;
            if (! rate.configure (source, 48000, 2)
                || ! route.armQuiescent ({identity, 48000, 1, stereo, maxAge, resume}, epoch, true)) return false;
            std::uint64_t sequence = 0;
            const auto put = [&](std::uint64_t capture, std::uint64_t now)
            {
                const auto bytes = helperPacket (source, 2, sequence + 1, sequence * 512, 512, 440.0, capture);
                ++sequence;
                return app::forwardAdmittedPostHelperAudio (route, hello, admitted, consent, bytes.data(), bytes.size(), now, &rate);
            };
            const auto step = 512ull * 1000000000ull / source;
            auto now = arrival (startNs, 512, source);
            if (put (startNs, now) != Result::forwarded || ! route.productFrameAccepted (epoch)) return false;
            if (resume)
            {
                route.publishMatch (app::planMatch ({-29, -8, 100, 100, epoch}, {-23, -8, 100, 100, epoch}, epoch));
                route.select (true);
            }
            // What the DAW hears: before the App is heard, the DAW's own block bit for bit. After that E, or silence.
            const app::RefOutput::Callback live {true, false, false, false, false, 0};
            int run = 0; // App blocks in a row: 5 ms of delay line and 5 ms of fade come first
            const auto hears = [&](std::uint64_t at, auto clock)
            {
                std::array<float, 256> l {}, r {};
                for (int i = 0; i < 256; ++i) { l[i] = 0.25f + static_cast<float> (i) * 1.0e-4f; r[i] = -l[i]; }
                const auto l0 = l, r0 = r;
                float* out[] {l.data(), r.data()};
                const bool app = route.render (out, 2, 256, 48000, clock (at), live, [] {});
                if (! app && (l != l0 || r != r0)) return -1;
                if (!app) { run = 0; return 0; }
                bool left = true; // the App ran out: 5 ms fading away, then silence and never the DAW
                for (int i = 240; i < 256; ++i) left = left && l[i] == 0.f && r[i] == 0.f;
                if (left) { run = 0; return 0; }
                if (++run <= 2)
                {
                    for (int i = 0; i < 256; ++i)
                        if (! std::isfinite (l[i]) || std::abs (l[i]) > .9f || ! std::isfinite (r[i]) || std::abs (r[i]) > .9f) return -1;
                    return 1;
                }
                // 440 Hz sine, 0.5 / -0.25 before the retained -6 dB match.
                // Phase varies with reblocking. Test amplitude and period.
                float peak = 0.f;
                for (int i = 0; i < 256; ++i)
                {
                    if (!std::isfinite(l[i]) || !std::isfinite(r[i]) || std::abs(l[i]+2*r[i])>1.e-5f) return -1;
                    peak = std::max(peak,std::abs(l[i]));
                    if (i >= 140 && std::abs(l[i] - l[i-109]) > .004f) return -1;
                }
                return std::abs(peak - .5f * std::pow(10.f,-.3f)) < .012f ? 1 : -1;
            };
            const auto still = [](std::uint64_t at) { return at; };
            // 350 ms without a turn: what waited is older than the limit.
            now = startNs + 350000000ull;
            if (! resume)
            {
                if (put (startNs + step, now) != Result::rejected || route.armed() || ! route.frameExpired()) return false;
                continue;
            }
            if (hears (now, still) != 0 || ! route.armed()) return false; // the held block expired unheard
            for (int i = 1; i <= 8; ++i)
                if (put (startNs + step * static_cast<std::uint64_t> (i), now) != Result::late
                    || ! route.armed() || route.frameExpired() || hears (now, still) != 0) return false;
            int heard = 0;
            std::uint64_t capture = now;
            for (int i = 0; i < 40; ++i, capture += step)
            {
                if (put (capture, arrival (capture, 512, source)) != Result::forwarded
                    || ! route.productFrameAccepted (epoch) || route.matchPercent() != 100) return false;
                const auto got = hears (arrival (capture, 512, source) + 1, still);
                if (got < 0) return false;
                heard += got;
            }
            if (heard < 36 || !route.initialMatchDisplay (epoch).known || std::abs(route.initialMatchDisplay(epoch).baseGainDb+6.f) > .001f) return false; // same gain, no new match
            // The callback is held up after it starts: judged again right before the output.
            const auto fresh = arrival (capture, 512, source);
            if (put (capture, fresh) != Result::forwarded) return false;
            int reads = 0;
            const auto heldUp = [&](std::uint64_t at) { return [&reads, at] { return ++reads == 1 ? at : at + maxAge + 1000000ull; }; };
            {
                // Only the 5 ms left in the delay line, fading out so that there is no click; then silence.
                std::array<float, 256> l {}, r {};
                for (int i = 0; i < 256; ++i) { l[i] = 0.25f + static_cast<float> (i) * 1.0e-4f; r[i] = -l[i]; }
                float* out[] {l.data(), r.data()};
                if (! route.render (out, 2, 256, 48000, heldUp (fresh + 1), live, [] {}) || reads < 2 || ! route.armed()) return false;
                for (int i = 240; i < 256; ++i) if (l[i] != 0.f || r[i] != 0.f) return false;
            }
            now = capture + 1000000ull;
            // Sound from the future is not a stall.
            if (put (now + 400000000ull, now + 100000000ull) != Result::rejected || route.armed()) return false;
        }
    // A first block that is already late never starts a comparison.
    app::RefOutput route; PostAppRateConverter rate;
    const app::RefOutput::Format admitted {identity, 44100, 1, stereo, maxAge, true};
    const auto first = helperPacket (44100, 2, 1, 0, 512, 440.0, startNs);
    return rate.configure (44100, 48000, 2)
        && route.armQuiescent ({identity, 48000, 1, stereo, maxAge, true}, epoch, true)
        && app::forwardAdmittedPostHelperAudio (route, hello, admitted, consent, first.data(), first.size(),
                                                startNs + maxAge + 1, &rate) == Result::rejected
        && ! route.armed();
}

// Nothing captured before the stall may reach the output after it, and the
// receiver's numbering goes on without a break.
bool skippedLookBackIsSilent()
{
    PostAppRateConverter c;
    if (! c.configure (44100, 48000, 2)) return false;
    std::uint64_t next = 0, sequence = 0; double peak = 0.0; bool numbered = true, listen = false;
    const auto emit = [&](const std::uint8_t* bytes, std::size_t size)
    {
        wire::Audio o {};
        if (wire::decodeAudio (bytes, size, o) != wire::Error::none || o.firstFrame != next || o.sequence != ++sequence)
            numbered = false;
        next = o.firstFrame + o.frames;
        for (std::uint32_t i = 0; listen && i < o.frames * 2u; ++i)
        {
            float v; const auto bits = wire::load32 (o.pcm + i * 4u);
            std::memcpy (&v, &bits, sizeof (v));
            peak = std::max (peak, static_cast<double> (std::abs (v)));
        }
        return true;
    };
    const auto push = [&](std::uint64_t index, double hz, std::uint64_t capture, std::uint64_t now, wire::Audio& in,
                          std::vector<std::uint8_t>& bytes)
    {
        bytes = helperPacket (44100, 2, index + 1, index * 512, 512, hz, capture);
        return wire::decodeAudio (bytes.data(), bytes.size(), in) == wire::Error::none && c.push (in, now, maxAge, 1, emit);
    };
    wire::Audio in {}; std::vector<std::uint8_t> bytes;
    if (! push (0, 440.0, startNs, arrival (startNs, 512, 44100), in, bytes)) return false;
    const auto resumed = startNs + 400000000ull;
    if (push (1, 440.0, startNs + 11600000ull, resumed, in, bytes) || ! c.lateAfterStart()) return false;
    c.skipLate (in);
    if (c.deadlineRejected()) return false;
    listen = true; // 0 Hz is a silent block: only a leaked look-back can be heard
    return push (2, 0.0, resumed, arrival (resumed, 512, 44100), in, bytes) && numbered && sequence == 2 && peak == 0.0;
}
