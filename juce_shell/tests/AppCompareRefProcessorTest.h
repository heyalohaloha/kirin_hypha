#pragma once
#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostAppMatch.h"
#include "../src/HyphaReferenceAppEntry.h"
#include <future>
#include <thread>

namespace hypha::tests::app_ref
{
// Optional offscreen proof. No picker, capture, project or active host.
inline void renderAppComparisonStates()
{
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_APP_PANELS", {});
    if (output.isEmpty()) return;
    const juce::File folder (output);
    if (! folder.isDirectory()) throw std::runtime_error ("APP preview destination");
    i18n::ScopedLanguage language (i18n::Language::japanese);
    reference_ui::AppEntry entry;
    entry.setSize (520, 28);
    using Snapshot = app_compare::PostAppSnapshot;
    using Phase = Snapshot::Phase;
    Snapshot view;
    const auto writePreview = [&] (const juce::String& key, const juce::Image& rendered) {
        const auto file = folder.getChildFile (key + ".png");
        if (file.exists()) throw std::runtime_error ("APP preview already exists");
        juce::FileOutputStream stream (file);
        if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (rendered, stream))
            throw std::runtime_error ("APP preview write");
    };
    const auto save = [&] (const juce::String& key) {
        entry.display (view);
        const auto rendered = entry.createComponentSnapshot (entry.getLocalBounds(), true, 2.f);
        // Probe each side inside its top edge, outside text, ring and dots.
        const auto fill = [&] (const char* id) {
            auto* side = entry.findChildWithID (id);
            if (! side) throw std::runtime_error ("APP preview missing side");
            return rendered.getPixelAt (2 * side->getBounds().getCentreX(), 8);
        };
        const auto daw = fill ("reference-app-daw");
        const auto app = fill ("reference-app-app");
        const bool limited = key == "07-limited" || key == "10-shortfall";
        const bool hearsApp = key == "03-app" || limited;
        auto* appSide = entry.findChildWithID ("reference-app-app");
        const auto bounds = appSide->getBounds();
        const auto dot = rendered.getPixelAt (2 * bounds.getRight() - 25, 2 * bounds.getCentreY());
        if ((dot == hypha::COL_COPPER) != limited)
            throw std::runtime_error ("APP limited monitor dot");
        if (hearsApp ? app.getBlue() <= app.getRed() + 12 || app.getBlue() <= daw.getBlue() + 12
                     : daw.getRed() <= daw.getBlue() + 10 || daw.getRed() <= app.getRed() + 12)
            throw std::runtime_error ("APP preview wrong listening side");
        writePreview (key, rendered);
    };
    view.phase = Phase::idle; view.hostLive = true;
    save ("01-choose");
    view.generation = 1; view.phase = Phase::matching; view.matchPercent = 64;
    view.dawSignal = true; view.appSignal = true;
    save ("02-matching");
    // Read the middle of the triangle, away from the progress ring.
    const auto indicators = [&] (bool dawSignal, bool appSignal)
    {
        view.dawSignal = dawSignal;
        view.appSignal = appSignal;
        entry.display (view);
        const auto image = entry.createComponentSnapshot (entry.getLocalBounds(), true, 2.f);
        const auto marked = [&] (const char* id)
        {
            auto* side = entry.findChildWithID (id);
            if (! side) throw std::runtime_error ("APP missing source side");
            const auto box = side->getBounds();
            const auto x = 2 * box.getX(), y = 2 * box.getCentreY();
            return image.getPixelAt (x + 29, y) != image.getPixelAt (x + 29, y - 12);
        };
        if (marked ("reference-app-daw") == dawSignal || marked ("reference-app-app") == appSignal)
            throw std::runtime_error ("APP missing-source triangle");
        // Preserve exactly the two frames whose triangle positions were checked above.
        if (view.phase == Phase::matching && ! dawSignal && appSignal)
            writePreview ("08-daw-play", image);
        if (view.phase == Phase::listening && view.hearingApp && dawSignal && ! appSignal)
            writePreview ("09-app-play", image);
    };
    indicators (false, true);
    indicators (true, false);
    indicators (false, false);
    indicators (true, true);
    view.phase = Phase::listening; view.matchPercent = 100; view.hearingApp = true;
    save ("03-app");
    indicators (true, false);
    if (entry.findChildWithID ("reference-app-app")->getTitle() != hypha::i18n::tr ("Start playback in the selected app."))
        throw std::runtime_error ("APP playback prompt tooltip");
    indicators (true, true);
    view.monitorLimited = true;
    save ("07-limited");
    view.matchShortfallDb = 3.80178f;
    save ("10-shortfall");
   #if ! defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
    {
        reference_ui::AppEntry panel;
        panel.setSize (300, 172);
        auto sample = view;
        sample.selectedPid = 333;
        using Volume = app_compare::PostAppSnapshot::DirectVolume;
        const auto draw = [&] (float shortfall, float peak = 0.f, bool app = true, Volume volume = Volume::none) {
            sample.directVolume = volume;
            sample.matchShortfallDb = shortfall;
            sample.peakShortfallDb = peak;
            sample.hearingApp = app;
            panel.display (sample);
            return panel.createComponentSnapshot (panel.getLocalBounds(), true);
        };
        const auto normal = draw (0.f), threshold = draw (.5f), partial = draw (3.80178f);
        bool changed = false;
        for (int y = 0; y < normal.getHeight(); ++y)
            for (int x = 0; x < normal.getWidth(); ++x)
            {
                const auto pixel = normal.getPixelAt (x, y);
                if (pixel != threshold.getPixelAt (x, y))
                    throw std::runtime_error ("APP deficit shown at threshold");
                changed |= pixel != partial.getPixelAt (x, y);
            }
        if (! changed) throw std::runtime_error ("APP deficit hidden");
        writePreview ("11-shortfall-body", partial);
        const auto peaks = draw (0.f, .8f), both = draw (3.80178f, .8f), edge = draw (0.f, .5f);
        const auto away = draw (0.f, .8f, false), awayWithout = draw (0.f, 0.f, false);
        const auto equal = [] (const juce::Image& a, const juce::Image& b) {
            for (int y = 0; y < a.getHeight(); ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) return false;
            return true;
        };
        if (! equal (edge, normal) || ! equal (away, awayWithout)
            || equal (peaks, normal) || equal (both, peaks) || equal (both, partial))
            throw std::runtime_error ("APP current peak loss or initial shortfall confused");
        writePreview ("12-sustained-peak", peaks);
        writePreview ("13-both-shortfalls", both);
        const auto handoff = draw (0.f, 0.f, true, Volume::confirmed), mixed = draw (3.8f, .8f, true, Volume::confirmed);
        const auto pending = draw (3.8f, .8f, true, Volume::handedOff);
        const auto silent = draw (3.8f, .8f, false, Volume::confirmed);
        if (! equal (handoff, mixed) || equal (pending, handoff) || equal (pending, both) || equal (silent, handoff))
            throw std::runtime_error ("APP manual handoff was mixed with match or peak status");
        writePreview ("14-app-handoff", handoff);
        writePreview ("15-app-handoff-pending", pending);
    }
   #endif
    view.matchShortfallDb = 0.f;
    view.monitorLimited = false;
    view.hearingApp = false;
    save ("04-daw");
    view = {}; view.phase = Phase::unavailable; view.reason = app_compare::PostHelperLifecycle::Reason::permission;
    view.hostLive = true; view.dawSignal = true; // APP refused, the DAW still supplies A
    save ("05-unavailable");
    view = {}; view.phase = Phase::idle; view.twoMix = false;
    view.hostLive = true; view.dawSignal = true; // TRACK never hands off to APP
    save ("06-track");
}

// Same worker and paired 48 kHz meter as the product. Only the source of
// the two alternating square waves and the elapsed clock are synthetic.
inline void verifyInterruptedMatch()
{
    using Match = app_compare::PostAppMatch;
    using Status = Match::Result;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto pending = std::make_unique<KirinHyphaProcessorBase> (KirinHyphaProcessorBase::Role::Post);
    // Stopped AUTO / SIGNAL need a VST3 host to keep calling a silent plug-in.
    if (! std::isinf (pending->getTailLengthSeconds())) throw std::runtime_error ("VST3 tail keeps stopped calls");
    auto* endpoint = pending->appRefTrialEndpoint();
    if (! endpoint) throw std::runtime_error ("APP missing processor route");
    auto& route = *endpoint;
    if (! route.armQuiescent ({ identity, 48000, 1, stereo, 100000000 }, epoch, true))
        throw std::runtime_error ("APP pending match arm");
    Match::Clock::time_point now {};
    Match match (epoch, now);
    constexpr int ticks = 48000 * 10 / frames;
    static_assert (ticks * frames == 480000);
    std::uint64_t seq = 0, ns = 100;
    const auto send = [&] (float a, bool heard, Status expected, bool silentApp = false, bool belowGate = false)
    {
        ++seq; ns += 1333333; now += std::chrono::nanoseconds (1333333);
        const auto sample = silentApp ? 0u : belowGate ? ((seq & 1) ? 0x358637bdu : 0xb58637bdu) : (seq & 1) ? 0x3e800000u : 0xbe800000u; // ±0.25
        if (seq == 1)
        {
            constexpr auto bytes = wire::audioHeaderBytes + frames * 8;
            std::array<std::uint8_t, wire::headerBytes + bytes> packet {};
            if (! wire::writeEnvelope (packet.data(), packet.size(), wire::Kind::audio, identity, bytes))
                throw std::runtime_error ("APP pending envelope");
            auto* p = packet.data() + wire::headerBytes;
            wire::store64 (p, 1); wire::store64 (p + 16, ns - 1);
            wire::store32 (p + 24, frames); wire::store32 (p + 28, 48000);
            wire::store32 (p + 32, frames * 8); wire::store32 (p + 36, 1);
            p[40] = static_cast<std::uint8_t> (stereo);
            p[41] = wire::timestampValid; p[42] = wire::pcmFloat32;
            for (int i = 0; i < frames * 2; ++i)
                wire::store32 (p + wire::audioHeaderBytes + i * 4, sample);
            if (! route.inputFirstApprovedProductFrame (epoch, packet.data(), packet.size(), ns))
                throw std::runtime_error ("APP pending first pair");
            route.select (true);
        }
        else if (! pushSized (route, seq, (seq - 1) * frames, ns, frames, sample, sample))
            throw std::runtime_error ("APP pending pair");
        std::array<float, frames> l {}, r {};
        const float input = (seq & 1) ? a : -a;
        l.fill (input); r.fill (input);
        float* out[] { l.data(), r.data() };
        if (route.render (out, 2, frames, 48000, ns, { true, false, false, false, false, 0 }, [] {}) != heard)
            throw std::runtime_error ("APP interrupted output");
        const float value = heard ? (silentApp ? 0.f : (seq & 1) ? .125f : -.125f) : input;
        for (int i = 0; i < frames; ++i)
            if (std::abs (l[i] - value) > 0.0001f || std::abs (r[i] - value) > 0.0001f)
                throw std::runtime_error ("APP stale gain or changed A");
        if (match.service (route, now) != expected) throw std::runtime_error ("APP interrupted worker result");
    };
    int editor = 0, replacement = 0;
    pending->setReferenceViewPresented (true, &editor);
    for (int i = 0; i < 1500; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 20) throw std::runtime_error ("APP missing initial pairs");
    now += std::chrono::seconds (61);
    for (int i = 0; i < 150; ++i) send (0.f, false, Status::pending);
    if (route.matchPercent() != 21 || route.dawSignal() || ! route.appSignal())
        throw std::runtime_error ("APP-only input must advance the APP counter by two ticks");
    for (int i = 0; i < 150; ++i) send (.0625f, false, Status::pending, true);
    if (route.matchPercent() != 22 || ! route.dawSignal() || route.appSignal())
        throw std::runtime_error ("DAW-only interval did not add two DAW ticks");
    for (int i = 0; i < 750; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 32) throw std::runtime_error ("APP lost valid pairs on pause");
    pending->selectReferenceA (false);
    pending->setReferenceViewPresented (false, &editor);
    for (int i = 0; i < 100; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 32 || ! route.wantsApp()) throw std::runtime_error ("APP hidden partial changed");
    pending->setReferenceViewPresented (true, &replacement);
    pending->setReferenceViewPresented (false, &editor);
    for (int i = 0; i < 750; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 42) throw std::runtime_error ("APP failed to resume after leaving REF");
    // (d) No editor refresh, worker turn or audio callback between the
    // context changes: the setter itself must cancel the partial window.
    pending->setMeterContextPreference (meter_context::MeterContext::trackStem, false);
    pending->setMeterContextPreference (meter_context::MeterContext::twoMix, false);
    if (route.wantsApp() || ! route.mustRestartMatch() || route.matchPercent() != 0)
        throw std::runtime_error ("APP unfinished match survived TRACK");
    send (.0625f, false, Status::pending);
    if (route.wantsApp() || route.mustRestartMatch() || route.matchPercent() != 0)
        throw std::runtime_error ("APP resumed automatically after TRACK");
    route.chooseApp (true);
    for (int i = 0; i < 1500; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 20) throw std::runtime_error ("APP retained pre-TRACK pairs");
    route.chooseApp (false);
    now += std::chrono::seconds (60);
    send (.0625f, false, Status::pending);
    if (route.matchPercent() != 0) throw std::runtime_error ("APP initial pairs retained");
    route.chooseApp (true);
    // A live APP tick also arrives while DAW is below gate, replacing 75 paired callbacks.
    for (int i = 1; i < ticks - 75; ++i)
    {
        if (i == 3751)
        {
            now += std::chrono::seconds (70);
            // Keep the DAW reference level constant while it finishes first.
            for (int j = 0; j < ticks / 2; ++j) send (.125f, false, Status::pending, true);
            if (route.matchPercent() != 75 || route.appSignal() || ! route.dawSignal())
                throw std::runtime_error ("DAW must finish independently during APP silence");
            for (int j = 0; j < 75; ++j) send (.75f, false, Status::pending, false, true);
            if (route.matchPercent() != 75 || route.appSignal())
                throw std::runtime_error ("APP nonzero E below absolute gate");
            for (int j = 0; j < 75; ++j) send (.000001f, false, Status::pending);
            if (route.matchPercent() != 75 || route.dawSignal() || ! route.appSignal())
                throw std::runtime_error ("APP nonzero A below absolute gate");
        }
        send (.125f, false, Status::pending);
    }
    send (.125f, false, Status::matched);
    send (.0625f, true, Status::matched);
    for (int i = 0; i < 749; ++i) send (.0625f, true, Status::matched, true);
    if (! route.appSignal()) throw std::runtime_error ("APP playback prompt before one second");
    send (.0625f, true, Status::matched, true);
    if (route.appSignal() || ! route.wantsApp() || route.matchPercent() != 100)
        throw std::runtime_error ("APP playback prompt lost selection or match");
    send (.0625f, true, Status::matched);
    if (! route.appSignal()) throw std::runtime_error ("APP playback prompt failed to clear");
    pending->selectReferenceA (false);
    pending->setReferenceViewPresented (false, &replacement);
    send (.0625f, true, Status::matched);
    pending->setReferenceViewPresented (true, &editor);
    send (.0625f, true, Status::matched);
    route.chooseApp (false);
    send (.0625f, false, Status::matched);
    route.chooseApp (true);
    send (.0625f, true, Status::matched);
}

inline void verifyProcessor (bool contendOwnership = false)
{
    ProductTestClock clock;
    if (! contendOwnership) verifyInterruptedMatch();
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (playing); p.setIsRecording (recording);
            p.setTimeInSamples (position);
            return p;
        }
        bool playing = true, recording = false;
        std::int64_t position = 0;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    KirinHyphaProcessorBase post (KirinHyphaProcessorBase::Role::Post);
    auto layout = post.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    if (! post.setBusesLayout (layout)) throw std::runtime_error ("REF APP stereo fixture");
    post.setPlayHead (&host);
    prepareFixtureProcessor (post, 48000, frames);
    if (contendOwnership && ! post.prepareAppTrialOwnershipFixture())
        throw std::runtime_error ("APP test requires the actual initialized Reference controller");
    auto* route = post.appRefTrialEndpoint();
    if (! route || ! arm (*route, clock.nanos())) throw std::runtime_error ("REF APP arm");
    if (! contendOwnership) renderAppComparisonStates();

    juce::AudioBuffer<float> audio (2, frames);
    juce::MidiBuffer midi;
    std::uint64_t sequence = 1;
    const auto go = [&] (bool expectE)
    {
        if (! push (*route, sequence++, clock.nanos())) throw std::runtime_error ("REF APP transport");
        std::array<float, frames> a[2];
        a[0].fill (-0.0f); a[1].fill (0.125f);
        for (int c = 0; c < 2; ++c)
            std::memcpy (audio.getWritePointer (c), a[c].data(), frames * sizeof(float));
        post.processBlock (audio, midi);
        for (int c = 0; c < 2; ++c)
        {
            if (expectE)
            {
                const float scalar = static_cast<float> (std::pow (10.0, -0.3));
                const float expected = (c == 0 ? 0.25f : -0.5f) * scalar;
                for (int i = 0; i < frames; ++i)
                    if (audio.getSample (c, i) != expected) throw std::runtime_error ("no matched E at REF output");
            }
            else if (std::memcmp (audio.getReadPointer (c), a[c].data(), frames * sizeof(float)) != 0)
                throw std::runtime_error ("APP guard changed A bits");
        }
        host.position += frames;
        clock.advanceBlock (frames, 48000);
    };
    go (false);
    if (contendOwnership)
    {
        using namespace std::chrono_literals;
        std::promise<void> entered, finished;
        auto enteredFuture = entered.get_future();
        auto finishedFuture = finished.get_future();
        std::atomic<bool> finishedWithOwnershipHeld { false };
        std::thread control ([&]
        {
            if (! post.withAppTrialOwnershipLocks ([&]
                {
                    entered.set_value();
                    finishedWithOwnershipHeld.store (finishedFuture.wait_for (2s) == std::future_status::ready);
                }))
                entered.set_exception (std::make_exception_ptr (
                    std::runtime_error ("APP test could not hold all three actual ownership locks")));
        });
        std::exception_ptr error;
        try
        {
            if (enteredFuture.wait_for (2s) != std::future_status::ready)
                throw std::runtime_error ("APP control barrier not established");
            enteredFuture.get(); // Propagate a missing real setup before testing any samples.
            go (false); // Receiver armed; deselected must keep A bit-identical.
            route->select (true);
            go (true); // Same callback still plays matched E with all three locks held.
            route->select (false);
        }
        catch (...) { error = std::current_exception(); }
        finished.set_value();
        control.join();
        if (error) std::rethrow_exception (error);
        if (! finishedWithOwnershipHeld.load())
            throw std::runtime_error ("APP processBlock waited on an ownership lock");
    }
    route->select (true); go (true);
    host.recording = true; go (false); host.recording = false;
    post.setNonRealtime (true); go (false); post.setNonRealtime (false);
    host.playing = false;
    go (true); // stopped transport, but a live real-time processBlock
    route->select (false); go (false);
    route->select (true); go (true); // same matched scalar, no second measurement
    host.recording = true; go (false); host.recording = false;
    post.setNonRealtime (true); go (false); post.setNonRealtime (false);
    route->confirmListening();
    post.setMeterContextPreference (meter_context::MeterContext::trackStem, false);
    go (false);
    post.setMeterContextPreference (meter_context::MeterContext::twoMix, false);
    go (false);
    if (route->mustRestartMatch() || route->matchPercent() != 100)
        throw std::runtime_error ("APP discarded completed match on TRACK");
    route->select (false); route->acknowledgeTrackReturn();
    route->chooseApp (true); route->select (true); go (true);
    host.playing = true;
    route->select (false); go (false);
    if (post.getLatencySamples() != 0) throw std::runtime_error ("REF APP added latency");
    post.releaseResources();
    if (route->armed()) throw std::runtime_error ("REF APP survived releaseResources");
    post.setPlayHead (nullptr);
}
inline void verifyReturnInterleave()
{
    ProductTestClock clock;
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (true); p.setTimeInSamples (sample); return p;
        }
        std::int64_t sample = 0;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    KirinHyphaProcessorBase post (KirinHyphaProcessorBase::Role::Post);
    auto layout = post.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    if (! post.setBusesLayout (layout)) throw std::runtime_error ("APP RETURN stereo fixture");
    post.setPlayHead (&host);
    prepareFixtureProcessor (post, 48000, frames);
    if (! post.prepareAppTrialOwnershipFixture()) throw std::runtime_error ("APP RETURN actual Reference controller");
    auto* route = post.appRefTrialEndpoint();
    if (! route || ! arm (*route, clock.nanos())) throw std::runtime_error ("APP RETURN arm");
    route->select (true);
    juce::AudioBuffer<float> audio (2, frames);
    juce::MidiBuffer midi;
    std::uint64_t sequence = 1;
    constexpr float a = 0.625f;
    const auto go = [&]
    {
        if (! push (*route, sequence++, clock.nanos())) throw std::runtime_error ("APP RETURN transport");
        for (int c = 0; c < 2; ++c) std::fill_n (audio.getWritePointer (c), frames, a);
        post.processBlock (audio, midi);
        host.sample += frames; clock.advanceBlock (frames, 48000);
    };
    const auto gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
    go();
    if (audio.getSample (0, 0) != 0.25f * gain)
        throw std::runtime_error ("APP RETURN positive control: APP did not play");
    post.appTrialHoldA(); // no selected Reference role; only the held A attenuation
    for (int i = 0; i < 32; ++i) go();
    const auto expectAttenuatedA = [&]
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < frames; ++i)
                if (std::abs (audio.getSample (c, i) - a * gain) > 1.0e-6f)
                    throw std::runtime_error ("APP replaced attenuated A at the RETURN interleave");
    };
    expectAttenuatedA();
    post.appTrialScheduleReturnInterleave();
    go();
    expectAttenuatedA();
    post.releaseResources();
    post.setPlayHead (nullptr);
}

}
