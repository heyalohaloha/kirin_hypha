#include "ProductTestClock.h"
#include "LiveBlindStatusProductChecks.h"
#include "AnalysisWorkerReceipt.h"
#include "ReferenceValidationStorageSandbox.h"
#include <iostream>
#include "TestProcessorStorage.h"
#include "PrecisionTraceTest.h"
#include "DoublePrecisionLiveAuditionTest.h"
#include "../src/signal/ProductRenderClock.h"
#include "../src/signal/PassiveObservation.h"
#include "../src/signal/LeakWitness.h"
#include "SpaceLiveContract.h"
#include "AppCompareRefProcessorTest.h"
namespace
{
using Processor = KirinHyphaProcessorBase;
void require (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
struct Host : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true); p.setTimeInSamples (position);
        p.setKirinAuxiliaryClockSource (source);
        p.setKirinAuxiliaryClockSamples (position + 960000);
        p.setKirinAuUsesHostTransportTimeline (true);
        return p;
    }
    std::int64_t position = 0;
    int source = 1;
};

// A stopped observer has no common timeline with the pair. An actual
// hit must still stop the ladder, including in between two service polls.
void verifyPositiveOnlyWitness()
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    WitnessBank bank;
    WitnessBank::Group group;
    group.relative = true;
    NativeBlockFacts f {};
    f.tick = 1000000000; f.prepare = 19; f.positionValid = 1; f.position = 4096;
    f.frames = 480; f.rate = 48000; f.channels = 2; f.wrapper = 2; f.precision = 32;
    f.transport = 1; f.recording = 1;
    require (bank.current (group, f.tick) == O::unobserved, "no registered witness");
    const WitnessBank::Key key { bank.install (9), 9 };
    group.master = true;
    group.observed.push_back (key);
    const auto feed = [&] (O input) {
        f.tick += 10000000;
        bank.observe (key, f, input);
    };
    feed (O::heard);
    require (bank.current (group, f.tick) == O::heard, "positive before pinning");
    for (int i = 0; i < 11; ++i) feed (O::quiet);
    require (group.expected() == O::unsynchronised && bank.current (group, f.tick) == group.expected()
             && bank.observation (group, 0, 480, f.tick) == O::invalid,
             "neither silence nor absence; no evidence without pinning");
    require (bank.pin (group) && bank.observation (group, 0, 480, f.tick) == O::unsynchronised,
             "fresh pinned observer permits review but never proves silence");
    auto absolute = group;
    absolute.relative = false;
    require (bank.current (absolute, f.tick) == O::invalid
             && bank.observation (absolute, 0, 480, f.tick) == O::invalid,
             "a relative input cannot satisfy a native witness");
    feed (O::heard);
    for (int i = 0; i < 11; ++i) feed (O::quiet);
    require (bank.current (group, f.tick) == O::heard
             && bank.current (group, f.tick + 100000000) == O::heard
             && bank.observation (group, 480, 960, f.tick) == O::heard && ! bank.pin (group),
             "a positive after pinning survives later quiet blocks");
    group.epochs = {};
    require (bank.pin (group) && bank.current (group, f.tick + 100000000) == O::invalid,
             "a stale input cannot be mistaken for no observer");
    f.tick += 90000000;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "a gap invalidates the old command");
    group.epochs = {};
    require (bank.pin (group), "new observation pins a new interval");
    ++f.prepare;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "reject a changed preparation");
    group.epochs = {};
    require (bank.pin (group), "pin after preparation");
    f.frames *= 2;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "changed block shape invalidates a pin");
    group.epochs = {};
    require (bank.pin (group), "pin after shape change");
    f.tick -= 10000000;
    feed (O::quiet);
    require (bank.current (group, f.tick) == O::invalid, "a duplicate tick invalidates a pin");
    bank.remove (key);
    require (bank.current (group, f.tick) == O::invalid, "removed is not absent");
}

// The stopped pair window proves order and a relative sample count only.
// It cannot be used as a VST3 continuous stamp, even after half a second.
void verifyPairRelativeClock()
{
    using namespace hypha::signal_product;
    using State = StoppedPairWindow::State;
    PreparedRun run {};
    run.preparation = 31; run.pair.generation = 77; run.pair.clock = 81;
    run.pair.plan = 23; run.pair.run = 37; run.pair.take = 42;
    run.pair.post.post = 1;
    for (auto* endpoint : { &run.pair.pre, &run.pair.post })
    {
        auto& h = endpoint->host;
        h.prepare = endpoint->post ? 19 : 17;
        h.clockEpoch = endpoint->post ? 23 : 29;
        h.clockSource = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        h.rate = 48000; h.frames = 480; h.precision = 32; h.channels = 2; h.wrapper = 2;
    }
    const auto block = [] (Word turn, bool post, Word period = 10000000) {
        NativeBlockFacts f {};
        f.tick = 1000000000 + turn * period + (post ? 1000 : 0);
        f.prepare = post ? 19 : 17;
        f.position = 3072; f.positionValid = 1;
        f.rate = 48000; f.frames = 480; f.channels = 2; f.wrapper = 2; f.precision = 32;
        f.transport = 1; f.recording = 1;
        f.render = post ? 914 : -189; // meaningless, must not become a position
        return f;
    };
    StoppedPairWindow window (run);
    for (Word n = 0; n < 54; ++n)
    {
        const auto worker = 17 + (n % 2);
        const auto a = window.push (false, block (n, false), worker);
        const auto z = window.push (true, block (n, true), worker);
        require (a.state == (n < 51 ? State::gathering : State::relative)
                 && a.state == z.state && a.offset == n * 480 && a.offset == z.offset,
                 "both sides close the same stopped interval, with one worker per turn");
    }
    // Short elapsed time or too few complete frames cannot independently qualify.
    for (const Word period : { 5000000u, 20000000u })
    {
        StoppedPairWindow shortRun (run);
        const Word count = period == 5000000 ? 60 : 30;
        for (Word n = 0; n < count; ++n)
            for (bool post : { false, true })
                require (shortRun.push (post, block (n, post, period), 1).state == State::gathering,
                         "both elapsed time and sample count required");
    }
    auto moved = block (54, false);
    ++moved.position;
    require (window.push (false, moved, 1).state == State::unknown && window.failed()
             && window.push (false, block (54, false), 1).state == State::unknown,
             "seek rejects the whole generation, even on return");
    const auto rejects = [&] (auto edit) {
        StoppedPairWindow bad (run);
        auto f = block (0, true);
        edit (f);
        require (bad.push (false, block (0, false), 7).state == State::gathering
                 && bad.push (true, f, 7).state == State::unknown && bad.failed(),
                 "reject invalid POST before closing the PRE interval");
    };
    rejects ([] (auto& f) { ++f.position; });
    rejects ([] (auto& f) { f.positionValid = 0; });
    rejects ([] (auto& f) { ++f.prepare; });
    rejects ([] (auto& f) { f.transport = 0; });
    rejects ([] (auto& f) { f.transport = 2; });
    rejects ([] (auto& f) { f.recording = 2; });
    rejects ([] (auto& f) { f.recording = 0; });
    rejects ([] (auto& f) { f.offline = 1; });
    rejects ([] (auto& f) { f.bypass = 1; });
    rejects ([] (auto& f) { f.busy = 1; });
    rejects ([] (auto& f) { f.source = 1; });
    rejects ([] (auto& f) { --f.frames; });
    rejects ([] (auto& f) { --f.rate; });
    rejects ([] (auto& f) { --f.channels; });
    rejects ([] (auto& f) { f.precision = 64; });
    rejects ([] (auto& f) { f.wrapper = 1; });
    rejects ([] (auto& f) { f.tick -= 1000; });
    rejects ([] (auto& f) { f.tick += 99999000; });
    StoppedPairWindow late (run), other (run), twice (run), reversed (run);
    require (reversed.push (true, block (0, true), 1).state == State::unknown,
             "POST cannot open a stopped interval");
    require (twice.push (false, block (0, false), 1).state == State::gathering
             && twice.push (false, block (1, false), 1).state == State::unknown,
             "second PRE cannot cover an omitted POST");
    require (other.push (false, block (0, false), 1).state == State::gathering
             && other.push (true, block (0, true), 2).state == State::unknown,
             "reject a worker change inside the pair");
    require (late.push (false, block (0, false), 1).state == State::gathering
             && late.push (true, block (0, true), 1).state == State::gathering
             && late.push (false, block (10, false), 1).state == State::unknown,
             "a 100 ms gap for either role is terminal");
    ProductRenderClock authority (run);
    hypha::HostProcessClock host;
    host.positionSamples = 3072; host.hasPosition = true;
    host.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    hypha::signal_measure::NativeRenderAuthority::Facts facts;
    require (! authority.observe (false, host, facts) && ! authority.observe (true, host, facts)
             && ! facts.source && ! facts.clockId, "relative counts do not impersonate native stamps");
    PassiveObservation passivePre;
    HostEvidence evidence;
    for (Word n = 0; n < 54; ++n)
    {
        for (bool post : { false, true })
        {
            const auto f = block (n, post);
            if (! post)
            {
                require (passivePre.observeNativeBlock (f) == (n >= 50)
                         && passivePre.read (evidence, f.tick) == (n >= 50),
                         "the initial stopped role must observe half a second");
                if (n >= 50)
                    require (evidence.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR && evidence.clockEpoch,
                             "only a new generation may propose a pair-relative window");
            }
            require (authority.accept (post, f) && authority.gathering (post) == (n < 51),
                     "the pair independently establishes both halves");
            require (authority.observe (post, host, facts) == (n >= 51),
                     "an incomplete window cannot supply a relative position");
            if (n >= 51)
                require (facts.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                         && facts.position == static_cast<std::int64_t> (n * 480)
                         && facts.clockId == run.pair.clock && facts.epoch == run.preparation
                         && ! authority.observe (post, host, facts), "one pair receipt per callback");
        }
    }
    auto next = run;
    ++next.pair.run; ++next.pair.take;
    ProductRenderClock successor (next, authority.stoppedWindow());
    for (bool post : { false, true })
        require (successor.accept (post, block (54, post)) && successor.observe (post, host, facts)
                 && facts.position == 54 * 480 && facts.source == KIRIN_HYPHA_CLOCK_STOPPED_PAIR,
                 "an adjacent stage cannot rewind the pair coordinate");
    auto changed = block (55, false);
    ++changed.position;
    require (! passivePre.observeNativeBlock (changed) && ! passivePre.read (evidence, changed.tick)
             && ! successor.accept (false, changed) && ! successor.observe (false, host, facts)
             && ! authority.accept (false, block (56, false)),
             "position change revokes the shared window across successors");
    run.pair.pre.host.clockSource = run.pair.post.host.clockSource = 1;
    StoppedPairWindow legacy (run);
    require (legacy.push (false, block (0, false), 1).state == State::unknown,
             "losing a native stamp cannot convert an in-flight native preparation");
    ProductRenderClock nativeClock (run);
    host.auxiliary = { 48000, hypha::AuxiliaryClockSource::vst3Continuous, true };
    for (bool post : { false, true })
    {
        auto native = block (0, post);
        native.source = 1;
        native.render = host.auxiliary.samples;
        require (nativeClock.accept (post, native) && nativeClock.observe (post, host, facts)
                 && facts.source == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE
                 && facts.position == host.auxiliary.samples && facts.clockId == run.pair.clock
                 && facts.epoch == run.preparation, "continuous stamps keep their native provenance");
    }
    require (! nativeClock.accept (false, block (1, false)) && ! nativeClock.observe (false, host, facts),
             "disappearance of continuous samples revokes PRE even on a stable playhead");
}

template <typename Float>
void verifySpaceAaxChunkClock (Processor::Role role)
{
    hypha::tests::ProductTestClock clock;
    struct ChunkClock final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (true); p.setTimeInSamples (project);
            p.setPpqPosition (double (project) / 24000.0); p.setBpm (120.0);
            p.setKirinAuxiliaryClockSource (3);
            if (available) p.setKirinAuxiliaryClockSamples (engine);
            return p;
        }
        std::int64_t project = 0, engine = 960000;
        bool available = true;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AAX);
    Processor processor (role);
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    require (processor.setBusesLayout (layout), "AAX chunk SPACE negotiates actual stereo buses");
    processor.setProcessingPrecision (sizeof (Float) == sizeof (double)
        ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    processor.setPlayHead (&host); hypha::tests::prepareFixtureProcessor (processor, 48'000, 256);
    LiveTimingFixtureAccess::configureAaxClock (processor);
    hypha::observatory::View view (role == Processor::Role::Pre ? hypha::observatory::Role::pre : hypha::observatory::Role::post);
    view.setVisible (true); view.setSpaceLiveTap (&processor.spaceLive()); view.setDomain (hypha::observatory::Domain::space);
    auto& screen = hypha::tests::space_live_contract::display (view);
    juce::AudioBuffer<Float> audio (2, 256); juce::MidiBuffer midi;
    std::size_t written = 0;
    const auto sample = [] (std::size_t index, int channel) {
        return float (index + 1) / 131072.0f * (channel == 0 ? 1.0f : -1.0f);
    };
    const auto process = [&] {
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i)
            audio.setSample (c, i, Float (sample (written + std::size_t (i), c)));
        juce::AudioBuffer<Float> original; original.makeCopyOf (audio);
        processor.processBlock (audio, midi); screen.refresh (clock.nanos()); written += 256;
        require (! screen.frame().samples.empty(), "AAX chunk publishes fresh original A on every callback");
        const auto count = screen.frame().samples.size();
        for (std::size_t i = 0; i < count; ++i)
            require (hypha::tests::space_live_contract::sameSample (screen.frame().samples[i].left, sample (written - count + i, 0))
                     && hypha::tests::space_live_contract::sameSample (screen.frame().samples[i].right, sample (written - count + i, 1)),
                     "AAX chunk SPACE keeps every latest sample in order, without duplicate or missing PCM");
        for (int c = 0; c < 2; ++c)
            require (std::memcmp (audio.getReadPointer (c), original.getReadPointer (c), 256 * sizeof (Float)) == 0,
                     "AAX chunk SPACE preserves every A bit in both precisions");
        host.engine += 256; clock.advanceBlock (256, 48'000);
    };
    const auto chunk = [&] (bool expectFresh = false) {
        const auto previous = screen.frame().span;
        for (int sub = 0; sub < 4; ++sub)
        {
            process();
            if (sub == 0 && expectFresh)
                require (screen.frame().samples.size() == 256 && screen.frame().span != previous,
                         "seek, Reset or engine proof loss immediately discards the old SPACE window");
        }
        host.project += 1024; // same project position for four callbacks, then an exact chunk step
    };
    const auto fill = [&] {
        for (int i = 0; i < 5; ++i) chunk();
        require (screen.frame().samples.size() == 3840,
                 "proven AAX chunks accumulate the full ordered 80 ms SPACE window");
        const auto span = screen.frame().span; chunk();
        require (screen.frame().span == span && screen.frame().samples.size() == 3840,
                 "subsequent AAX chunks retain full display density without false seek resets");
    };
    chunk(); require (screen.frame().samples.size() == 256, "unclosed repeated reports never prove a chunk");
    fill();
    for (const auto destination : { 32768, -8192 })
    { host.project = destination; chunk (true); fill(); }
    processor.kirinHostTimelineReset (true, true); processor.reset(); chunk (true); fill();
    host.engine += 256; chunk (true); fill(); // project alone appears continuous
    host.available = false; chunk (true);
    require (screen.frame().samples.size() == 256, "missing engine clock cannot retain a stale chunk proof");
    host.available = true; chunk (true); fill();
    LiveTimingFixtureAccess::configureAaxClock (processor, false); chunk (true);
    require (screen.frame().samples.size() == 256, "uncertified AAX reports cannot borrow an old chunk proof");
    LiveTimingFixtureAccess::configureAaxClock (processor); chunk (true); fill();
    require (processor.spaceLive().enabled() && screen.running() && processor.getLatencySamples() == 0,
             "chunk recovery retains SPACE selection, visible demand and zero latency");
    view.setSpaceLiveTap (nullptr); processor.setPlayHead (nullptr); processor.releaseResources();
}

template <typename Float>
void verifySpaceAuRenderClock (Processor::Role role)
{
    hypha::tests::ProductTestClock clock;
    struct RenderClock final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; // No transport callback: playing remains false.
            p.setTimeInSamples (position); p.setKirinAuUsesHostTransportTimeline (false);
            return p;
        }
        std::int64_t position = 0;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnit);
    Processor processor (role);
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    require (processor.setBusesLayout (layout), "AU render-clock fixture negotiates actual stereo buses");
    processor.setProcessingPrecision (sizeof (Float) == sizeof (double)
        ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    processor.setPlayHead (&host); hypha::tests::prepareFixtureProcessor (processor, 48'000, 64);
    hypha::observatory::View view (role == Processor::Role::Pre ? hypha::observatory::Role::pre : hypha::observatory::Role::post);
    view.setVisible (true); view.setSpaceLiveTap (&processor.spaceLive()); view.setDomain (hypha::observatory::Domain::space);
    auto& screen = hypha::tests::space_live_contract::display (view);
    juce::AudioBuffer<Float> audio (2, 64); juce::MidiBuffer midi;
    int block = 0;
    const auto process = [&] (std::size_t expected) {
        ++block;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 64; ++i)
            audio.setSample (c, i, Float (0.1 + block * 0.01 + i * 0.00001 + c * 0.003));
        juce::AudioBuffer<Float> original; original.makeCopyOf (audio);
        processor.processBlock (audio, midi); screen.refresh (clock.nanos());
        if (screen.frame().samples.size() != expected)
            std::cerr << "AU SPACE role=" << int (role) << " precision=" << sizeof (Float) * 8
                      << " block=" << block << " samples=" << screen.frame().samples.size() << " expected=" << expected << '\n';
        require (screen.frame().samples.size() == expected, "AU render-only clock keeps only the continuous input span");
        for (int c = 0; c < 2; ++c)
            require (std::memcmp (audio.getReadPointer (c), original.getReadPointer (c), 64 * sizeof (Float)) == 0,
                     "AU render-only SPACE preserves every A bit in both precisions");
        for (std::size_t i = 0; i < 64; ++i)
        {
            const auto sample = screen.frame().samples[expected - 64 + i];
            require (hypha::tests::space_live_contract::sameSample (sample.left, float (original.getSample (0, int (i))))
                     && hypha::tests::space_live_contract::sameSample (sample.right, float (original.getSample (1, int (i)))),
                     "AU seek/reset recovery contains the exact fresh input samples");
        }
        host.position += 64; clock.advanceBlock (64, 48'000);
    };
    processor.vuLive().setEnabled (true);
    process (64); process (128);
    auto span = screen.frame().span;
    const auto engine = processor.analysisDisplayGeneration();
    const auto needle = processor.vuLive().level (0);
    processor.prepareToPlay (48'000, 1024);
    require (engine != 0 && engine == processor.analysisDisplayGeneration()
             && std::isfinite (needle) && processor.vuLive().level (0) == needle,
             "AU block-size reprepare keeps the analysis engine and the live VU");
    process (192);
    require (screen.frame().span == span, "AU block-size reprepare keeps the continuous SPACE window");
    host.position = 4096; process (64);
    require (screen.frame().span != span, "forward render seek without transport cannot mix old points");
    process (128); span = screen.frame().span;
    host.position = 0; process (64);
    require (screen.frame().span != span, "backward render seek without transport cannot mix old points");
    process (128);
    for (const auto transport : { 0, 1, 2 })
    {
        span = screen.frame().span;
        // The AU wrapper's actual processor notification, followed by its normal reset call.
        // Render position stays continuous: only the forwarded Reset generation can cut it.
        processor.kirinHostTimelineReset (transport != 0, transport == 1); processor.reset();
        process (64);
        require (screen.frame().span != span && processor.spaceLive().enabled(),
                 "AU Reset cuts the window without cancelling visible SPACE demand");
        process (128);
    }
    require (processor.getLatencySamples() == 0, "AU render-only SPACE adds zero latency");
    processor.prepareToPlay (96'000, 1024);
    require (processor.analysisDisplayGeneration() != 0 && processor.analysisDisplayGeneration() != engine,
             "a real AU rate change retires the old display generation");
    view.setSpaceLiveTap (nullptr); processor.setPlayHead (nullptr); processor.releaseResources();
}

void verifySpaceBurstExpiry (Processor::Role role, juce::AudioProcessor::WrapperType wrapper)
{
    hypha::tests::ProductTestClock clock;
    Host host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
    Processor processor (role);
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    require (processor.setBusesLayout (layout), "SPACE burst fixture negotiates actual stereo buses");
    processor.setPlayHead (&host); hypha::tests::prepareFixtureProcessor (processor, 48'000, 512);
    hypha::observatory::View view (role == Processor::Role::Pre ? hypha::observatory::Role::pre : hypha::observatory::Role::post);
    view.setVisible (true); view.setSpaceLiveTap (&processor.spaceLive()); view.setDomain (hypha::observatory::Domain::space);
    auto& screen = hypha::tests::space_live_contract::display (view);
    juce::AudioBuffer<float> buffer (2, 512); juce::MidiBuffer midi;
    const auto process = [&] (int block) {
        for (int i = 0; i < 512; ++i)
        {
            const float sample = float (block * 512 + i + 1) / 8192.0f;
            buffer.setSample (0, i, sample); buffer.setSample (1, i, -sample);
        }
        juce::AudioBuffer<float> original; original.makeCopyOf (buffer);
        processor.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            require (std::memcmp (buffer.getReadPointer (c), original.getReadPointer (c), 512 * sizeof (float)) == 0,
                     "SPACE burst leaves every original A bit intact");
        host.position += 512;
    };
    for (int i = 0; i < 8; ++i)
    { if (i != 0) clock.advance (std::chrono::milliseconds (1)); process (i); }
    screen.refresh (clock.nanos());
    require (screen.frame().samples.size() == 3840, "processBlock burst reaches the visible SPACE window");
    const auto previous = screen.frame().span;
    // Suspend the writer inside a publication. The real timer must clear its last accepted
    // processBlock trace even when every intervening read reports contention.
    using namespace hypha::tests::space_live_contract;
    (processor.spaceLive().*displayMember (BeginWriteMember {}))();
    clock.advance (std::chrono::milliseconds (120)); tick (screen);
    require (screen.frame().samples.size() == 3840, "busy timer retains the trace at the exact deadline");
    clock.advance (std::chrono::nanoseconds (1)); tick (screen);
    require (screen.frame().samples.empty() && screen.running() && processor.spaceLive().enabled(),
             "real display timer expires busy PCM without cancelling the selected page");
    clock.advance (std::chrono::milliseconds (16)); tick (screen);
    require (screen.frame().samples.empty(), "repeated busy timer reads cannot revive expired PCM");
    (processor.spaceLive().*displayMember (EndWriteMember {})) (screen.frame().callbackNanos);
    clock.advance (std::chrono::milliseconds (14)); process (8); tick (screen);
    require (screen.frame().span != previous && screen.frame().samples.size() == 512,
             "first resumed processBlock shows a fresh span immediately, retaining SPACE selection");
    for (int i = 0; i < 512; ++i)
    {
        const float sample = float (8 * 512 + i + 1) / 8192.0f;
        require (hypha::tests::space_live_contract::sameSample (screen.frame().samples[std::size_t (i)].left, sample)
                 && hypha::tests::space_live_contract::sameSample (screen.frame().samples[std::size_t (i)].right, -sample),
                 "visible recovery contains only the exact new callback samples");
    }
    require (processor.getLatencySamples() == 0, "SPACE burst adds no latency");
    view.setSpaceLiveTap (nullptr); processor.setPlayHead (nullptr); processor.releaseResources();
}

void verify (Processor::Role role, int channels, int delayMs, bool realControl)
{
    hypha::tests::ProductTestClock clock;
    Host host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor processor (role);
    auto layout = processor.getBusesLayout();
    const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    layout.inputBuses.set (0, set); layout.outputBuses.set (0, set);
    require (processor.setBusesLayout (layout), "layout admitted");
    constexpr int frames = 2048;
    processor.setPlayHead (&host); hypha::tests::prepareFixtureProcessor (processor, 96000, frames);
    processor.spaceLive().setEnabled (true);
    require (LiveTimingFixtureAccess::configureVst3Clock (processor, "REAPER", "7.71"), "host policy");
    require (! LiveTimingFixtureAccess::timingRingPublished (processor), "regression requires no shared memory");
    juce::AudioBuffer<float> buffer (channels, frames);
    juce::MidiBuffer midi;
    for (int block = 0; block < 6; ++block)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (delayMs));
        if (realControl) hypha::live_compare::testCallbackNanos.store (0);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames; ++i) buffer.setSample (ch, i, 0.125f);
        processor.processBlock (buffer, midi);
        hypha::tests::awaitAnalysisInput (processor);
        const auto reading = LiveTimingFixtureAccess::aaxLocalClock (processor);
        require (reading.valid && reading.start == host.position,
                 "slow callback must retain the actual processor's analysis clock");
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames; ++i)
                require (buffer.getSample (ch, i) == 0.125f, "normal A remains bit identical");
        require (processor.getLatencySamples() == 0, "zero latency");
        hypha::space_live::Snapshot screen;
        require (processor.spaceLive().read (screen, 0) == (channels == 2 ? hypha::space_live::Read::ready : hypha::space_live::Read::empty),
                 "optional SPACE copy follows actual callbacks and never invents stereo on mono");
        host.position += frames; clock.advanceBlock (frames, 96000);
    }
    clock.advance (std::chrono::milliseconds (600));
    processor.processBlock (buffer, midi);
    require (! LiveTimingFixtureAccess::aaxLocalClock (processor).valid, "explicit gap retires analysis");
    processor.releaseResources();
}
}
int main (int argc, char** argv)
try
{
    ReferenceValidationStorageSandbox sandbox;
    juce::ScopedJuceInitialiser_GUI init;
    const auto mode = argc == 2 ? juce::String (argv[1]) : juce::String {};
    if (mode == "--app-ref-return-only")
    {
        hypha::tests::app_ref::verifyReturnInterleave();
        std::cout << "APP REF preserves every attenuated A sample at the RETURN interleave\n";
        return 0;
    }
    if (mode == "--app-ref-locks-only")
    {
        hypha::tests::app_ref::verifyProcessor (true);
        std::cout << "APP REF callback finished with local, handle and reference control locks held\n";
        return 0;
    }
    if (mode == "--app-ref-only")
    {
        hypha::tests::app_ref::verifyProcessor();
        std::cout << "REF APP POST processBlock: E positive, stop/record/offline/deselect A bits unchanged\n";
        return 0;
    }
    if (mode.isEmpty() || mode == "--space-aax-only")
    {
        for (auto role : { Processor::Role::Pre, Processor::Role::Post })
        { verifySpaceAaxChunkClock<float> (role); verifySpaceAaxChunkClock<double> (role); }
        std::cout << "SPACE AAX chunks: PRE/POST float/double, ordered 3840 samples, seek/Reset/engine/certificate recovery PASS\n";
        if (mode == "--space-aax-only") return 0;
    }
    if (mode == "--double-precision-layout-only") { hypha::tests::precision::verifyDoublePrecisionListenLayout(); return 0; }
    if (mode == "--double-precision-live-only") { hypha::tests::precision::verifyDoublePrecisionLiveAudition(); return 0; }
    if (mode == "--double-precision-parity-only")
    {
        hypha::tests::precision::verifyDoublePrecisionListenLayout();
        hypha::tests::precision::verifyDoublePrecisionParity(); hypha::tests::precision::verifyPrecisionTrace();
        return 0;
    }
    // The optional negative control uses the old real-clock route under exactly the same
    // assertion; it must fail with 175 ms callbacks. It is not a normal CTest item.
    if (argc > 1) { verify (Processor::Role::Pre, 2, 175, true); return 0; }
    hypha::tests::verifyBlindInterruptionStatus();
    for (auto role : { Processor::Role::Pre, Processor::Role::Post })
    { verifySpaceAuRenderClock<float> (role); verifySpaceAuRenderClock<double> (role); }
    verifyPairRelativeClock();
    verifyPositiveOnlyWitness();
    std::cout << "SPACE AU render-only clock: PRE/POST float/double, seek and continuous-clock Reset PASS\n";
    for (auto role : { Processor::Role::Pre, Processor::Role::Post })
        for (auto wrapper : { juce::AudioProcessor::wrapperType_AudioUnit, juce::AudioProcessor::wrapperType_VST3,
                              juce::AudioProcessor::wrapperType_AAX }) verifySpaceBurstExpiry (role, wrapper);
    std::cout << "SPACE busy expiry: real processBlock -> frame timer, PRE/POST AU/VST3/AAX PASS\n";
    for (auto role : { Processor::Role::Pre, Processor::Role::Post })
        for (int channels : { 1, 2 })
            for (int delayMs : { 0, 40, 175 }) verify (role, channels, delayMs, false);
    std::cout << "processor clock: PRE/POST mono/stereo, 0/40/175 ms, gap, bit identity, zero latency; "
                 "Blind missing-project callback/status/teardown/recovery PASS\n";
}
catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
