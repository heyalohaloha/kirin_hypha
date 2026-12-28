// The Mac helper sends the app at its output device rate; a DAW at another
// rate must still get every APP block, converted, numbered and timed so the
// unchanged receiver accepts it (12-21: Studio Pro / Logic 48 kHz stayed at
// 0% while Spotify played at 44.1 kHz). The helper's own packet is judged like
// the receiver judges one (first sequence, age, future, finite) before any of
// its audio is converted, and a block is accepted or refused whole.
#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostAppRateConverter.h"
#include "../src/app_compare/PostHelperAudioIngress.h"

#include <cstdio>
#include <vector>

namespace
{
namespace wire = kirin::app_compare::wire;
namespace app = hypha::app_compare;
using app::PostAppRateConverter;
using namespace hypha::tests::app_ref;
constexpr double tau = 6.283185307179586;
constexpr std::uint64_t maxAge = 200000000; // the receiver's 200 ms
constexpr std::uint64_t startNs = 5000000000ull;

std::vector<std::uint8_t> helperPacket (std::uint32_t rate, int channels, std::uint64_t sequence,
                                        std::uint64_t firstFrame, std::uint32_t count, double hz,
                                        std::uint64_t captureNs, double amplitude = 1.0)
{
    const auto pcm = count * static_cast<std::uint32_t> (channels) * 4u;
    const auto body = static_cast<std::uint32_t> (wire::audioHeaderBytes) + pcm;
    std::vector<std::uint8_t> bytes (wire::headerBytes + body);
    wire::writeEnvelope (bytes.data(), bytes.size(), wire::Kind::audio, identity, body);
    auto* p = bytes.data() + wire::headerBytes;
    wire::store64 (p, sequence); wire::store64 (p + 8, firstFrame); wire::store64 (p + 16, captureNs);
    wire::store32 (p + 24, count); wire::store32 (p + 28, rate); wire::store32 (p + 32, pcm);
    wire::store32 (p + 36, 1); p[40] = static_cast<std::uint8_t> (channels == 1 ? wire::Layout::mono : stereo);
    p[41] = wire::timestampValid; p[42] = wire::pcmFloat32; p[43] = 0; wire::store32 (p + 44, 0);
    for (std::uint32_t f = 0; f < count; ++f)
        for (int c = 0; c < channels; ++c)
        {
            const float v = static_cast<float> (amplitude * (c ? -0.25 : 0.5)
                                                * std::sin (tau * hz * static_cast<double> (firstFrame + f) / rate));
            std::uint32_t bits; std::memcpy (&bits, &v, sizeof (bits));
            wire::store32 (p + wire::audioHeaderBytes + (f * static_cast<std::uint32_t> (channels) + static_cast<std::uint32_t> (c)) * 4u, bits);
        }
    return bytes;
}

// The decoded view points into the bytes: the caller keeps them alive.
wire::Audio decoded (const std::vector<std::uint8_t>& bytes)
{
    wire::Audio in {};
    wire::decodeAudio (bytes.data(), bytes.size(), in);
    return in;
}

// Time a packet can arrive: after its last frame was captured.
std::uint64_t arrival (std::uint64_t capture, std::uint32_t frames, std::uint32_t rate)
{
    return capture + static_cast<std::uint64_t> (static_cast<double> (frames) * 1.0e9 / rate) + 500000;
}

bool convertCase (std::uint32_t from, std::uint32_t to, int channels, std::uint32_t block)
{
    PostAppRateConverter converter;
    if (! converter.configure (from, to, channels) || ! converter.converting()) return false;
    app::RefOutput route;
    const auto layout = channels == 1 ? wire::Layout::mono : stereo;
    if (! route.armQuiescent ({identity, to, 1, layout, maxAge}, epoch, true)) return false;
    const double hz = 1000.0;
    std::uint64_t inFrames = 0, outFrames = 0, outSequence = 0, nextFrame = 0;
    double sumSquares[2] {}, sumExpected[2] {};
    std::uint64_t measured = 0, lastCapture = 0;
    bool first = true, ok = true;
    for (std::uint64_t s = 1; s <= 400 && ok; ++s)
    {
        const auto capture = startNs + static_cast<std::uint64_t> (static_cast<double> (inFrames) * 1.0e9 / from);
        const auto now = arrival (capture, block, from);
        const auto bytes = helperPacket (from, channels, s, inFrames, block, hz, capture);
        const auto in = decoded (bytes);
        inFrames += block;
        ok = converter.push (in, now, maxAge, 1, [&](const std::uint8_t* b, std::size_t n)
        {
            wire::Audio o {};
            if (wire::decodeAudio (b, n, o) != wire::Error::none || o.rateHz != to || o.sequence != ++outSequence
                || o.firstFrame != nextFrame || o.layout != layout || o.clockDomain != 1) return false;
            // Time of the converted frame matches the source clock within 2 us.
            const double expected = static_cast<double> (startNs) + static_cast<double> (o.firstFrame) * 1.0e9 / to;
            if (std::abs (static_cast<double> (converter.outputTimestamp()) - expected) > 2000.0 || converter.outputTimestamp() <= lastCapture
                || o.captureNs > now) return false;
            lastCapture = converter.outputTimestamp();
            // Exact oldest tap on a continuous source, including packet-wise ns truncation.
            const auto center = o.firstFrame * from / to;
            const auto lookBack=static_cast<std::uint64_t>(converter.lookAheadFrames()-1);
            const auto earliest = center > lookBack ? center-lookBack : 0;
            const auto offset = earliest % block;
            if (o.captureNs != startNs + (earliest - offset) * 1000000000ull / from
                                    + offset * 1000000000ull / from) return false;
            for (std::uint32_t f = 0; f < o.frames; ++f)
            {
                const auto index = o.firstFrame + f;
                for (int c = 0; c < channels; ++c)
                {
                    float v; const auto bits = wire::load32 (o.pcm + (f * static_cast<std::uint32_t> (channels) + static_cast<std::uint32_t> (c)) * 4u);
                    std::memcpy (&v, &bits, sizeof (v));
                    if (index*from > static_cast<std::uint64_t>(converter.lookAheadFrames())*to) // past the leading zeros of the filter
                    {
                        const double want = (c ? -0.25 : 0.5) * std::sin (tau * hz * static_cast<double> (index) / to);
                        sumSquares[c] += static_cast<double> (v) * v; sumExpected[c] += want * want;
                        if (std::abs (v - want) > 0.002) return false; // same tone, same phase
                    }
                }
                if (index*from > static_cast<std::uint64_t>(converter.lookAheadFrames())*to) ++measured;
            }
            nextFrame = o.firstFrame + o.frames; outFrames += o.frames;
            // Nothing renders here; the receiver's ring takes the first 48 packets,
            // each judged against the arrival time, not its own capture time.
            if (o.sequence > 48) return true;
            const bool accepted = first ? route.inputFirstApprovedProductFrame (epoch, b, n, now)
                                        : route.input (b, n, now);
            first = false;
            return accepted;
        });
    }
    if (! ok || measured < 1000) return false;
    // The receiver took the converted packets and the length follows the rates.
    const auto readyFrames=inFrames-static_cast<std::uint64_t>(converter.lookAheadFrames());
    const auto wanted=(readyFrames*to+from-1)/from;
    if (outFrames != wanted) return false;
    for (int c = 0; c < channels; ++c)
        if (std::abs (10.0 * std::log10 (sumSquares[c] / sumExpected[c])) > 0.01) return false;
    return route.productFrameAccepted (epoch);
}

bool breaksAreNotSmoothed()
{
    PostAppRateConverter converter;
    if (! converter.configure (44100, 48000, 2)) return false;
    const auto now = startNs + 20000000;
    const auto a = helperPacket (44100, 2, 1, 0, 256, 440.0, startNs);
    const auto b = helperPacket (44100, 2, 3, 256, 256, 440.0, startNs + 5804988); // sequence 2 missing
    const auto c = helperPacket (44100, 2, 2, 300, 256, 440.0, startNs + 5804988); // frames do not follow
    const auto x = decoded (a), y = decoded (b), z = decoded (c);
    const auto sink = [](const std::uint8_t*, std::size_t) { return true; };
    if (! converter.push (x, now, maxAge, 1, sink) || converter.push (y, now, maxAge, 1, sink)
        || converter.push (z, now, maxAge, 1, sink)) return false;
    const auto other = helperPacket (48000, 2, 2, 256, 256, 440.0, startNs + 5804988); // rate changed
    return ! converter.push (decoded (other), now, maxAge, 1, sink);
}

// The receiver refuses a stream that does not start at 1, an old block, a block
// from the future and non-finite PCM; so does the converter, before converting.
bool inputIsJudgedLikeTheReceiver()
{
    int emitted = 0;
    const auto sink = [&](const std::uint8_t*, std::size_t) { ++emitted; return true; };
    const auto fresh = [](std::uint64_t seq, std::uint64_t capture, std::uint32_t frames = 512)
    { return helperPacket (44100, 2, seq, 0, frames, 440.0, capture); };
    const auto now = startNs + 300000000;
    const auto tryOne = [&](const std::vector<std::uint8_t>& bytes, std::uint64_t at)
    {
        PostAppRateConverter c;
        return c.configure (44100, 48000, 2) && c.push (decoded (bytes), at, maxAge, 1, sink);
    };
    if (tryOne (fresh (2, now - 20000000), now)) return false;               // first sequence 2
    if (tryOne (fresh (1, now - 250000000, 16), now)) return false;          // 250 ms old (audit: 16 old frames)
    if (tryOne (fresh (1, now + 100000), now)) return false;                 // 0.1 ms in the future
    auto bad = helperPacket (44100, 2, 1, 0, 512, 440.0, now - 20000000);
    wire::store32 (bad.data() + wire::headerBytes + wire::audioHeaderBytes + 40, 0x7fc00000u); // NaN
    if (tryOne (bad, now)) return false;
    if (emitted != 0) return false;
    return tryOne (fresh (1, now - 20000000), now) && emitted == 1;
}

// 44.1 -> 96 kHz, 2048 frames yields two packets; the second starts 42.7 ms
// after the source capture. Arriving only 10 ms after it, the block is refused
// before the first packet is published.
bool splitBlockIsJudgedWhole()
{
    PostAppRateConverter converter;
    if (! converter.configure (44100, 96000, 2)) return false;
    int emitted = 0;
    const auto sink = [&](const std::uint8_t*, std::size_t) { ++emitted; return true; };
    const auto bytes = helperPacket (44100, 2, 1, 0, 2300, 440.0, startNs);
    const auto in = decoded (bytes);
    if (converter.push (in, startNs + 10000000, maxAge, 1, sink) || emitted != 0) return false;
    PostAppRateConverter later;
    return later.configure (44100, 96000, 2)
        && later.push (in, arrival (startNs, 2300, 44100), maxAge, 1, sink) && emitted == 2;
}

// A DAW choice or a new measurement changes the receiver's selection: the old
// tone held in the filter's look-back must not reach the output after it.
bool selectionDropsLookBack()
{
    PostAppRateConverter kept, dropped;
    if (! kept.configure (44100, 48000, 2) || ! dropped.configure (44100, 48000, 2)) return false;
    std::uint64_t frames = 0;
    double keptTail = 0.0, droppedTail = 0.0;
    std::uint64_t keptNext = 0, droppedNext = 0;
    bool numbered = true;
    for (std::uint64_t s = 1; s <= 12; ++s)
    {
        const bool after = s > 8; // silence after the selection changed
        const auto capture = startNs + static_cast<std::uint64_t> (static_cast<double> (frames) * 1.0e9 / 44100);
        const auto bytes = helperPacket (44100, 2, s, frames, 512, 1000.0, capture, after ? 0.0 : 1.0);
        const auto in = decoded (bytes);
        frames += 512;
        const auto now = arrival (capture, 512, 44100);
        const auto measure = [&numbered, after](double& tail, std::uint64_t& next)
        {
            return [&numbered, &tail, &next, after](const std::uint8_t* b, std::size_t n)
            {
                wire::Audio o {};
                if (wire::decodeAudio (b, n, o) != wire::Error::none || o.firstFrame != next) numbered = false;
                next = o.firstFrame + o.frames;
                if (after)
                    for (std::uint32_t i = 0; i < o.frames * 2u; ++i)
                    {
                        float v; const auto bits = wire::load32 (o.pcm + i * 4u);
                        std::memcpy (&v, &bits, sizeof (v));
                        tail = std::max (tail, static_cast<double> (std::abs (v)));
                    }
                return true;
            };
        };
        if (! kept.push (in, now, maxAge, 1, measure (keptTail, keptNext))
            || ! dropped.push (in, now, maxAge, after ? 2 : 1, measure (droppedTail, droppedNext)))
            return false;
    }
    // Same numbering (the receiver keeps its sequence); only the old tone is gone.
    return numbered && keptNext == droppedNext && keptTail > 0.01 && droppedTail == 0.0;
}

#include "AppCompareStallRecovery.h"

// The real ingress: converted packets reach the receiver armed at the DAW rate;
// a refused helper packet stops the route like any other refused packet.
bool convertedReceiverDrop()
{
    using Result = app::PostHelperAudioResult;
    const app::PostHelperHello hello {app::PostHelperHelloKind::offer, epoch, identity.sessionLow, identity.sessionHigh};
    const app::RefOutput::Format admitted {identity, 44100, 1, stereo, maxAge, true};
    app::RefOutput route;
    PostAppRateConverter rate;
    if (!rate.configure (44100, 48000, 2)
        || !route.armQuiescent ({identity, 48000, 1, stereo, maxAge / 2, true}, epoch, true)) return false;
    const auto send = [&](std::uint64_t index, std::uint64_t now)
    {
        const auto bytes = helperPacket (44100, 2, index + 1, index * 512, 512, 440.,
                                         startNs + index * 11609977);
        return app::forwardAdmittedPostHelperAudio (route, hello, admitted,
            app::PostHelperRefCommands::CaptureAdmission::userPermitted, bytes.data(), bytes.size(), now, &rate);
    };
    // The receiver has a tighter deadline than the converter. A discarded
    // packet advances the wire cursor but must not renew the worker's lease.
    return send (0, startNs + 12000000) == Result::forwarded
        && send (1, startNs + 150000000) == Result::late && route.lastInputWasLate() && route.armed();
}

bool ingressConvertsAndStops()
{
    const app::RefOutput::Format admitted {identity, 44100, 1, stereo, maxAge};
    const app::PostHelperHello hello {app::PostHelperHelloKind::offer, epoch, identity.sessionLow, identity.sessionHigh};
    constexpr auto consent = app::PostHelperRefCommands::CaptureAdmission::userPermitted;
    using Result = app::PostHelperAudioResult;
    const auto start = [&](app::RefOutput& route, PostAppRateConverter& rate)
    {
        return rate.configure (44100, 48000, 2) && route.armQuiescent ({identity, 48000, 1, stereo, maxAge}, epoch, true);
    };
    {
        app::RefOutput route; PostAppRateConverter rate;
        if (! start (route, rate)) return false;
        const auto one = helperPacket (44100, 2, 1, 0, 512, 440.0, startNs);
        const auto now = arrival (startNs, 512, 44100);
        if (app::forwardAdmittedPostHelperAudio (route, hello, admitted, consent, one.data(), one.size(), now, &rate)
                != Result::forwarded || ! route.productFrameAccepted (epoch))
            return false;
        // Next block stamped in the future: refused and the route stops.
        const auto two = helperPacket (44100, 2, 2, 512, 512, 440.0, now + 1000000);
        if (app::forwardAdmittedPostHelperAudio (route, hello, admitted, consent, two.data(), two.size(), now + 2000, &rate)
                != Result::rejected || route.armed())
            return false;
    }
    {
        app::RefOutput route; PostAppRateConverter rate;
        if (! start (route, rate)) return false;
        const auto late = helperPacket (44100, 2, 2, 0, 512, 440.0, startNs); // stream starts at 2
        return app::forwardAdmittedPostHelperAudio (route, hello, admitted, consent, late.data(), late.size(),
                                                   arrival (startNs, 512, 44100), &rate) == Result::rejected
            && ! route.armed() && ! route.productFrameAccepted (epoch);
    }
}

// v392l: 16 frames captured at 5.000 s are held; the next block's capture
// jumped 210 ms though its frames follow on. The held tone must not go out
// timed by the new block. A continuous stream keeps its look-back.
bool staleHeldAudioIsNotRetimed()
{
    const auto run = [](std::uint64_t secondCapture, double& peak)
    {
        PostAppRateConverter c;
        if (! c.configure (44100, 48000, 2)) return false;
        int emitted = 0;
        const auto none = [&](const std::uint8_t*, std::size_t) { ++emitted; return true; };
        const auto one = helperPacket (44100, 2, 1, 0, 16, 1000.0, startNs);
        if (! c.push (decoded (one), startNs + 1000000, maxAge, 1, none) || emitted != 0) return false;
        const auto two = helperPacket (44100, 2, 2, 16, 512, 1000.0, secondCapture, 0.0); // silence
        return c.push (decoded (two), arrival (secondCapture, 512, 44100), maxAge, 1,
                       [&peak](const std::uint8_t* b, std::size_t n)
                       {
                           wire::Audio o {};
                           if (wire::decodeAudio (b, n, o) != wire::Error::none) return false;
                           for (std::uint32_t i = 0; i < o.frames * 2u; ++i)
                           {
                               float v; const auto bits = wire::load32 (o.pcm + i * 4u);
                               std::memcpy (&v, &bits, sizeof (v));
                               peak = std::max (peak, static_cast<double> (std::abs (v)));
                           }
                           return true;
                       });
    };
    double jumped = 0.0, continuous = 0.0;
    if (! (run (startNs + 210000000, jumped) && jumped == 0.0
           && run (startNs + 362812, continuous) && continuous > 0.01)) // 16 / 44.1 kHz later
        return false;
    // v392m: the clock is only 1 ms off the frame count, but the held tone is
    // 200.5 ms old when the next block arrives: it is silence, not retimed.
    PostAppRateConverter c;
    if (! c.configure (44100, 48000, 2)) return false;
    const auto none = [](const std::uint8_t*, std::size_t) { return true; };
    const auto one = helperPacket (44100, 2, 1, 0, 16, 1000.0, startNs);
    if (! c.push (decoded (one), startNs + 1000000, maxAge, 1, none)) return false;
    const auto two = helperPacket (44100, 2, 2, 16, 512, 1000.0, startNs + 1362812, 0.0);
    double peak = 0.0;
    std::uint64_t firstAt = 0;
    const bool ok = c.push (decoded (two), startNs + 200500000, maxAge, 1,
                            [&](const std::uint8_t* b, std::size_t n)
                            {
                                wire::Audio o {};
                                if (wire::decodeAudio (b, n, o) != wire::Error::none) return false;
                                if (! firstAt) firstAt = o.captureNs;
                                for (std::uint32_t i = 0; i < o.frames * 2u; ++i)
                                {
                                    float v; const auto bits = wire::load32 (o.pcm + i * 4u);
                                    std::memcpy (&v, &bits, sizeof (v));
                                    peak = std::max (peak, static_cast<double> (std::abs (v)));
                                }
                                return true;
                            });
    return ok && peak == 0.0 && startNs + 200500000 - firstAt <= maxAge;
}

#include "AppConvertedSelection.h"

// v392m: two 2048-frame blocks, 44.1 -> 96 kHz, the second captured 3.74 ms
// earlier than its frames say. Output times still only go forward.
bool outputTimesOnlyGoForward()
{
    PostAppRateConverter c;
    if (! c.configure (44100, 96000, 2)) return false;
    std::uint64_t last = 0;
    bool forward = true;
    const auto sink = [&](const std::uint8_t* b, std::size_t n)
    {
        wire::Audio o {};
        if (wire::decodeAudio (b, n, o) != wire::Error::none) return false;
        forward = forward && c.outputTimestamp() > last;
        last = c.outputTimestamp();
        return true;
    };
    const auto one = helperPacket (44100, 2, 1, 0, 2048, 440.0, startNs);
    const auto two = helperPacket (44100, 2, 2, 2048, 2048, 440.0, startNs + 42700000);
    return c.push (decoded (one), arrival (startNs, 2048, 44100), maxAge, 1, sink)
        && c.push (decoded (two), arrival (startNs + 42700000, 2048, 44100), maxAge, 1, sink) && forward;
}

// v392m: 24 s of 16-frame blocks on a clock 100 ppm fast keep the tone: no
// look-back is dropped for drift that left the history long ago.
bool shortBlocksOnADriftingClockKeepTheTone()
{
    PostAppRateConverter c;
    if (! c.configure (44100, 48000, 2)) return false;
    double energy = 0.0;
    std::uint64_t samples = 0;
    std::uint64_t frames = 0;
    for (std::uint64_t s = 1; s <= 66150; ++s)
    {
        const auto capture = startNs + static_cast<std::uint64_t> (static_cast<double> (frames) * 1.0e9 / 44100 * 1.0001);
        const auto bytes = helperPacket (44100, 2, s, frames, 16, 1000.0, capture);
        frames += 16;
        if (! c.push (decoded (bytes), arrival (capture, 16, 44100), maxAge, 1,
                      [&](const std::uint8_t* b, std::size_t n)
                      {
                          wire::Audio o {};
                          if (wire::decodeAudio (b, n, o) != wire::Error::none) return false;
                          if (o.firstFrame != samples) return false;
                          for (std::uint32_t i = 0; i < o.frames * 2u; i += 2)
                          {
                              float v; const auto bits = wire::load32 (o.pcm + i * 4u);
                              std::memcpy (&v, &bits, sizeof (v));
                              energy += v * v;
                              const auto want = 0.5 * std::sin (tau * samples / 48.0);
                              if (samples > 200 && std::abs (v - want) > 0.002) return false;
                              if (++samples % 48 == 0)
                              {
                                  if (std::abs (std::sqrt (energy / 48) - std::sqrt (0.125)) > 0.002) return false;
                                  energy = 0;
                              }
                          }
                          return true;
                      }))
            return false;
    }
    return samples > 23 * 48000;
}

// The receiver accepts a block exactly 200 ms old; the converter judges the
// integer time it writes the same way (no 1 ns early refusal).
bool ageBoundaryMatchesTheReceiver()
{
    int emitted = 0;
    const auto sink = [&](const std::uint8_t*, std::size_t) { ++emitted; return true; };
    const auto bytes = helperPacket (44100, 2, 1, 0, 512, 440.0, startNs);
    PostAppRateConverter exact, over;
    return exact.configure (44100, 48000, 2) && exact.push (decoded (bytes), startNs + maxAge, maxAge, 1, sink)
        && emitted == 1 && over.configure (44100, 48000, 2)
        && ! over.push (decoded (bytes), startNs + maxAge + 1, maxAge, 1, sink) && emitted == 1;
}

// Only a discard of what the receiver held moves the worker's revision: the
// first plain selection keeps the continuous input's look-back (v392l).
bool plainSelectionKeepsLookBack()
{
    app::RefOutput route;
    if (! route.armQuiescent ({identity, 48000, 1, stereo, maxAge}, epoch, true)) return false;
    const auto before = route.choiceRevisionForWorker();
    route.select (true);
    if (route.choiceRevisionForWorker() != before) return false;
    route.select (false); // drops what the receiver held
    return route.choiceRevisionForWorker() != before;
}

bool sameRateAndUnsupportedDoNotConvert()
{
    PostAppRateConverter converter;
    return converter.configure (48000, 48000, 2) && converter.passThrough() && ! converter.converting()
        && ! converter.configure (44100, 22050, 2) && ! converter.converting() && ! converter.passThrough()
        && ! converter.configure (44100, 48000, 3);
}
}

int main()
{
    struct Case { std::uint32_t from, to; int channels; std::uint32_t block; };
    const Case cases[] {{44100, 48000, 2, 512}, {48000, 44100, 2, 512}, {48000, 96000, 2, 4096},
                        {96000, 44100, 2, 64}, {96000, 48000, 2, 960}, {48000, 44100, 1, 441},
                        {44100, 96000, 2, 4096}};
    int conversionFailures = 0;
    for (const auto& c : cases)
        if (! convertCase (c.from, c.to, c.channels, c.block))
        {
            std::fprintf (stderr, "convert %u -> %u ch%d block %u failed\n", c.from, c.to, c.channels, c.block);
            ++conversionFailures;
        }
    struct Named { const char* name; bool (*run)(); };
    const Named checks[] {{"discard at capacity", discardAtCapacity}, {"middle deadline", middleSegmentDeadline},
                          {"split reselection", selectionDuringSplit}, {"mixed deadline", [] { return convertedDeadline (false, false); }},
                          {"discard + drift", [] { return convertedDeadline (true, false); }},
                          {"silenced deadline", [] { return convertedDeadline (false, true); }},
                          {"expired ingress", [] { return expiredIngress (false); }},
                          {"future split ingress", [] { return expiredIngress (true); }}, {"breaks", breaksAreNotSmoothed}, {"input", inputIsJudgedLikeTheReceiver},
                          {"split", splitBlockIsJudgedWhole}, {"selection", selectionDropsLookBack},
                          {"converted receiver drop", convertedReceiverDrop}, {"ingress", ingressConvertsAndStops}, {"stalled ingress", stalledIngressResumes}, {"stalled look-back", skippedLookBackIsSilent}, {"same rate", sameRateAndUnsupportedDoNotConvert},
                          {"stale held", staleHeldAudioIsNotRetimed}, {"age boundary", ageBoundaryMatchesTheReceiver},
                          {"plain selection", plainSelectionKeepsLookBack}, {"forward times", outputTimesOnlyGoForward},
                          {"drifting short blocks", shortBlocksOnADriftingClockKeepTheTone}};
    int failures = 0;
    for (const auto& check : checks)
        if (! check.run())
        {
            std::fprintf (stderr, "%s failed\n", check.name);
            ++failures;
        }
    if (failures || conversionFailures) return 1;
    std::puts ("post app rate converter: 7 conversions, input, split, selection, ingress, stale held, age boundary, forward times, drift, stall recovery ok");
    return 0;
}
