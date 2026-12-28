// Included by PostAppRateConverterTest.cpp after the helper packet generator.
bool selectionDuringSplit()
{
    PostAppRateConverter c;
    app::RefOutput route;
    if (! c.configure (44100, 96000, 2)
        || ! route.armQuiescent ({identity, 96000, 1, stereo, maxAge}, epoch, true)) return false;
    const auto first = helperPacket (44100, 2, 1, 0, 2300, 440, startNs);
    auto now = arrival (startNs, 2300, 44100);
    const auto feed = [&](const auto& bytes)
    {
        const auto stamp = route.beginIngress();
        return c.push (decoded (bytes), now, maxAge, stamp.choice,
            [&](const std::uint8_t* packet, std::size_t n)
            {
                if (route.productFrameAccepted (epoch))
                    return route.input (packet, n, now, stamp);
                if (! route.inputFirstApprovedProductFrame (epoch, packet, n, now, stamp)) return false;
                route.publishMatch (app::planMatch ({-23,-8,100,100,epoch}, {-23,-8,100,100,epoch}, epoch));
                route.select (true);
                route.chooseApp (false); // newer DAW selection between converted halves
                route.select (false);
                return true;
            });
    };
    if (! feed (first)) return false;
    float l[64] {0.2f}, r[64] {0.2f};
    float* audio[] {l, r};
    route.noteDAW (audio, 2, 64, true);
    if (route.requestExistingMatch (epoch, now)) return false;
    route.chooseApp (true);
    route.select (true);
    const app::RefOutput::Callback cb {true, false, false, false, false, 0};
    if (route.render (audio, 2, 64, 96000, now, cb, [] {}) || l[0] != 0.2f) return false;
    const auto next = helperPacket (44100, 2, 2, 2300, 2300, 440, startNs + 52154195);
    now = arrival (startNs + 52154195, 2300, 44100);
    return feed (next) && route.render (audio, 2, 64, 96000, now, cb, [] {});
}

bool convertedDeadline (bool changed, bool nearLimit)
{
    PostAppRateConverter c;
    const unsigned target = nearLimit ? 48000 : 96000, frames = nearLimit ? 512 : 2300;
    auto receiver = std::make_unique<app::RefBlockReader::Capture>();
    app::RefBlockReader reader;
    if (! c.configure (44100, target, 2)
        || ! receiver->armQuiescent ({identity, target, 1, stereo, maxAge})) return false;
    const auto second = startNs + (nearLimit ? 11609977 : 42700000);
    const auto one = helperPacket (44100, 2, 1, 0, frames, 440, startNs);
    const auto two = helperPacket (44100, 2, 2, frames, frames, 440, second);
    auto now = arrival (startNs, frames, 44100);
    unsigned sent = 0;
    const auto submit = [&](const std::uint8_t* p, std::size_t n)
    {
        wire::Audio o {};
        if (wire::decodeAudio (p, n, o) != wire::Error::none || ! receiver->submit (p, n, now)) return false;
        ++sent;
        return now != arrival (startNs, frames, 44100) || reader.assemble (*receiver, o.frames, 2, now);
    };
    if (! c.push (decoded (one), now, maxAge, 1, submit)) return false;
    now = nearLimit ? second + 199800000 : arrival (second, frames, 44100);
    if (! c.push (decoded (two), now, maxAge, changed ? 2 : 1, submit)) return false;
    if (nearLimit) return sent == 2 && reader.assemble (*receiver, 128, 2, now);
    return sent == 4 && reader.assemble (*receiver, 128, 2, second + maxAge)
        && ! reader.current (*receiver, second + maxAge + 1)
        && receiver->invalidReason() == kirin::app_compare::Invalid::deadline;
}

bool expiredIngress (bool split)
{
    app::RefOutput route;
    PostAppRateConverter c;
    const app::PostHelperHello hello {app::PostHelperHelloKind::offer, epoch, identity.sessionLow, identity.sessionHigh};
    const auto bytes = helperPacket (44100, 2, 1, 0, split ? 2048 : 512, 440, startNs);
    return c.configure (44100, 96000, 2) && route.armQuiescent ({identity, 96000, 1, stereo, maxAge}, epoch)
        && app::forwardAdmittedPostHelperAudio (route, hello, {identity, 44100, 1, stereo, maxAge},
            app::PostHelperRefCommands::CaptureAdmission::userPermitted, bytes.data(), bytes.size(),
            startNs + (split ? 10000000 : maxAge + 1), &c) != app::PostHelperAudioResult::forwarded && route.frameExpired();
}

// Two converted halves fill the last slot and cross a DAW discard before
// the audio thread has consumed it. The old half must not fill or kill the ring.
bool discardAtCapacity()
{
    kirin::app_compare::Receiver<2> receiver;
    if (! receiver.armQuiescent ({identity, 48000, 1, stereo, maxAge})) return false;
    const auto submit = [&] (unsigned seq, std::uint64_t choice)
    {
        const auto b = helperPacket (48000, 2, seq, (seq - 1) * 32u, 32, 440, startNs + seq * 1000000);
        return receiver.submit (b.data(), b.size(), startNs + 5000000, choice);
    };
    const auto first = receiver.choice();
    if (! submit (1, first) || ! submit (2, first)) return false;
    receiver.retirePublished();
    if (! submit (3, first) || ! receiver.consumeRetirement() || ! submit (4, receiver.choice())) return false;
    kirin::app_compare::Receiver<2>::OutputBlock scratch;
    return receiver.acquire (scratch, startNs + 5000000) && scratch.captureNs == startNs + 4000000
        && receiver.invalidReason() == kirin::app_compare::Invalid::none;
}

// Segment timestamps can overlap in any order. Only the middle one expires.
// Compare the result to a reference stream with just that segment zeroed.
bool middleSegmentDeadline()
{
    const auto render = [] (bool older, bool silent, std::vector<std::uint8_t>& pcm)
    {
        PostAppRateConverter c;
        if (! c.configure (44100, 48000, 2)) return false;
        const auto firstNs = startNs + 50000000;
        for (unsigned i = 0; i < 3; ++i)
        {
            const auto when = i == 0 ? firstNs : i == 1 ? startNs : startNs + 100000000;
            const auto now = i < 2 ? firstNs + 1000000 : startNs + maxAge + (older ? 1 : 0);
            const auto b = helperPacket (44100, 2, i + 1, i * 8, i == 2 ? static_cast<unsigned>(c.lookAheadFrames()+48) : 8, 1000, when,
                                         silent && i == 1 ? 0. : 1.);
            if (! c.push (decoded (b), now, maxAge, 1, [&] (const std::uint8_t* bytes, std::size_t n)
            {
                wire::Audio o {};
                if (i != 2 || ! pcm.empty() || wire::decodeAudio (bytes, n, o) != wire::Error::none
                    || o.captureNs != (older ? firstNs : startNs)) return false;
                pcm.assign (o.pcm, o.pcm + o.pcmBytes);
                return true;
            })) return false;
        }
        return ! pcm.empty();
    };
    std::vector<std::uint8_t> exact, expired, reference;
    return render (false, false, exact) && render (true, false, expired) && render (false, true, reference)
        && exact != expired && expired == reference;
}
