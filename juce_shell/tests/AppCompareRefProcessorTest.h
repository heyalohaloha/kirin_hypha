#pragma once
#include "AppCompareRefFixture.h"
#include "AppCompareJoinModel.h"
#include "AppCompareMenuPanelProof.h"
#include "../src/app_compare/PostAppMatch.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/app_compare/PostHelperRefCommands.h"
#include <future>
#include <thread>

namespace hypha::tests::app_ref
{
// Always inspect the offscreen render. Only PNG export is optional. No picker, capture, project or active host.
inline void renderAppComparisonStates()
{
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_APP_PANELS", {});
    i18n::ScopedLanguage language (i18n::Language::japanese);
    reference_ui::AppEntry entry;
    entry.setSize (520, 28);
    using Snapshot = app_compare::PostAppSnapshot;
    using Phase = Snapshot::Phase;
    Snapshot view;
    const auto writePreview = [&] (const juce::String& key, const juce::Image& rendered) {
        if (! rendered.isValid()) throw std::runtime_error ("APP offscreen render");
        if (output.isEmpty()) return;
        const juce::File folder (output);
        if (! folder.isDirectory()) throw std::runtime_error ("APP preview destination");
        const auto file = folder.getChildFile (key + ".png");
        if (file.exists()) throw std::runtime_error ("APP preview already exists");
        juce::FileOutputStream stream (file);
        if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (rendered, stream))
            throw std::runtime_error ("APP preview write");
    };
    renderCompareMenuProof (writePreview);
    const auto save = [&] (const juce::String& key) {
        entry.display (view, hypha::app_compare::appProtectionFacts (view));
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
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage localized (language);
        reference_ui::AppEntry awaitingStart;
        awaitingStart.setSize (320, 180);
        Snapshot selected; selected.twoMix = true; selected.phase = Phase::ready;
        selected.generation = 71; selected.selectedPid = 8;
        awaitingStart.display (selected);
        auto* button = dynamic_cast<juce::Button*> (awaitingStart.findChildWithID ("reference-app-app"));
        const auto next = (language == i18n::Language::japanese ? i18n::tr ("Selected app") + " / " + i18n::tr ("Match levels") + "  " : juce::String()) // no name arrived (H728)
                        + i18n::tr ("App selected. Press the app button to start comparing.");
        if (! button || ! button->isEnabled() || button->getTooltip() != next)
            throw std::runtime_error ("an APP selection requiring confirmation names its next action");
        selected.awaitingAOutput = true;
        awaitingStart.display (selected);
        if (button->isEnabled() || button->getTooltip() == next)
            throw std::runtime_error ("waiting for the DAW route is not an offer to start APP");
        auto* control = dynamic_cast<juce::Button*> (awaitingStart.findChildWithID ("reference-app-app"));
        if (! control) throw std::runtime_error ("APP button");
        int requested = 0;
        awaitingStart.request = [&] (auto) { ++requested; };
        for (const auto phase : { Phase::opening, Phase::choosing, Phase::recovering })
        {
            auto oldMatch = selected;
            oldMatch.phase = phase; oldMatch.matchPercent = 100;
            oldMatch.awaitingAOutput = false; oldMatch.pendingReturnEpoch = 0;
            oldMatch.localDawOutputPending = false; oldMatch.hearingApp = false;
            awaitingStart.display (oldMatch);
            control->onClick(); // direct invocation also models a late UI activation
            if (control->isEnabled() || requested != 0)
                throw std::runtime_error ("an old completed match cannot offer APP during an unfinished transition");
        }
        for (const auto kind : { reference_ui::AppEntry::Reason::closed,
                                reference_ui::AppEntry::Reason::windowsOutputInvalidated,
                                reference_ui::AppEntry::Reason::outputDeviceChanged })
        {
            selected.phase = Phase::unavailable;
            selected.reason = kind;
            // A pending epoch stays authoritative even if a reconstructed
            // snapshot did not carry the derived awaiting flag.
            selected.awaitingAOutput = false;
            selected.pendingReturnEpoch = 72;
            awaitingStart.display (selected);
            control->onClick();
            if (control->isEnabled() || requested != 0
                || ! control->getTitle().contains (i18n::tr ("Wait for normal DAW output before comparing again.")))
                throw std::runtime_error ("retiring an app cannot reselect it before normal DAW output");
            selected.pendingReturnEpoch = 0;
            awaitingStart.display (selected);
            if (! control->isEnabled() || control->getTitle() != i18n::tr ("APP: %1").replace ("%1", i18n::tr ("Choose the app again and match levels anew.")))
                throw std::runtime_error ("fresh choice is available only after the current return");
        }
        control->onClick();
        if (requested != 1) throw std::runtime_error ("one fresh APP choice is forwarded");
    }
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
        if (marked ("reference-app-daw") == dawSignal // neither side sounds: the DAW is looked at first
            || marked ("reference-app-app") == (appSignal || (view.phase == Phase::matching && ! dawSignal)))
            throw std::runtime_error ("APP missing-source triangle");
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
    const auto sourceHint = i18n::tr ("The comparison values are from the last match against the DAW, not a streaming target.");
    const auto* appHelp = entry.findChildWithID ("reference-app-app");
    if (! appHelp || appHelp->getDescription().contains (sourceHint))
        throw std::runtime_error ("unwitnessed APP display cannot claim a measured Match");
    auto measured = view;
    measured.appSignal = true;
    measured.initialAppGainKnown = true;
    measured.originalWindowTicksPerSource = app_compare::matchWindowTicks;
    entry.display (measured);
    if (appHelp->getDescription().contains (sourceHint))
        throw std::runtime_error ("APP source note requires actual received audio");
    measured.appFrameReceived = true;
    entry.display (measured);
    if (! appHelp->getDescription().contains (sourceHint))
        throw std::runtime_error ("a live original APP match names the current DAW, not a platform");
    measured.awaitingAOutput = true;
    entry.display (measured);
    if (appHelp->getDescription().contains (sourceHint))
        throw std::runtime_error ("a retired match cannot keep a live source note");
    indicators (true, false);
    if (dynamic_cast<juce::Button*> (entry.findChildWithID ("reference-app-app"))->getTooltip() != hypha::i18n::tr ("Start playback in the selected app."))
        throw std::runtime_error ("APP playback prompt tooltip");
    indicators (true, true);
    view.monitorLimited = true;
    // H764: copper marks a measured peak loss of the current match, not the limiter flag alone.
    view.selectedPid = 8; view.appFrameReceived = true; view.initialAppGainKnown = true;
    view.originalWindowTicksPerSource = hypha::app_compare::matchWindowTicks;
    view.peakLossValid = true; view.peakShortfallDb = 1.f; view.limitReason = hypha::app_compare::AppLimitReason::peak;
    save ("07-limited");
    view.matchShortfallDb = 3.80178f;
    save ("10-shortfall");
    {
        reference_ui::AppEntry retryPanel;
        retryPanel.setSize (320, 180);
        auto* retry = dynamic_cast<juce::Button*> (retryPanel.findChildWithID ("reference-app-app"));
        for (const auto kind : {reference_ui::AppEntry::Reason::noEligibleAppListed,
                                reference_ui::AppEntry::Reason::hostRateChanged})
        {
            Snapshot failed; failed.phase = Phase::unavailable; failed.reason = kind;
            retryPanel.display (failed);
            if (! retry || ! retry->isEnabled() || ! retry->getTitle().contains (kind == reference_ui::AppEntry::Reason::hostRateChanged ? i18n::tr ("Choose the app again and match levels anew.") : juce::String ("APP")))
                throw std::runtime_error ("APP unavailable reason has an actual choose target");
            const auto name = kind == reference_ui::AppEntry::Reason::noEligibleAppListed
                ? "n243-app-none-listed-ja-320" : "n243-app-rate-changed-ja-320";
            writePreview (name, retryPanel.createComponentSnapshot (retryPanel.getLocalBounds(), true));
        }
        for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        {
            const i18n::ScopedLanguage localized (language);
            Snapshot changed; changed.twoMix = true; changed.phase = Phase::unavailable;
            changed.reason = reference_ui::AppEntry::Reason::hostRateChanged;
            changed.awaitingAOutput = true;
            retryPanel.display (changed);
            if (! retry || retry->getTooltip() != i18n::tr ("The DAW restarted audio processing. Waiting for normal DAW output."))
                throw std::runtime_error ("a prepare cannot confirm ordinary DAW audio");
            writePreview (language == i18n::Language::english ? "prepare-wait-en" : "prepare-wait-ja", retryPanel.createComponentSnapshot (retryPanel.getLocalBounds(), true));
            changed.awaitingAOutput = false;
            retryPanel.display (changed);
            if (retry->getTooltip() != i18n::tr ("The DAW restarted audio processing.") + " " + i18n::tr ("Choose the app again and match levels anew.") || retry->getTitle() != i18n::tr ("APP: %1").replace ("%1", i18n::tr ("Choose the app again and match levels anew.")))
                throw std::runtime_error ("after ordinary DAW output, start a fresh APP choice");
            writePreview (language == i18n::Language::english ? "prepare-again-en" : "prepare-again-ja", retryPanel.createComponentSnapshot (retryPanel.getLocalBounds(), true));
        }
       #if JUCE_WINDOWS
        if (app_compare::appCaptureOsSupported())
        {
            Snapshot failed; failed.phase = Phase::unavailable;
            failed.reason = reference_ui::AppEntry::Reason::captureUnavailable;
            failed.awaitingAOutput = true;
            retryPanel.display (failed);
            if (! retry || retry->getTooltip() != i18n::tr ("Cannot get audio from the app. Waiting for normal DAW output."))
                throw std::runtime_error ("an unconfirmed normal DAW route is not an APP retry");
            failed.awaitingAOutput = false;
            retryPanel.display (failed);
            if (! retry->isEnabled() || retry->getTooltip() != i18n::tr ("Cannot get audio from the app. Check that it plays on this PC, then press APP to choose again."))
                throw std::runtime_error ("generic APP capture failure offers local retry without guessing the endpoint");
        }
        if (app_compare::appCaptureOsSupported())
            for (const auto language : { i18n::Language::english, i18n::Language::japanese })
            {
                const i18n::ScopedLanguage localized (language);
                Snapshot failed; failed.twoMix = true; failed.phase = Phase::unavailable;
                failed.reason = reference_ui::AppEntry::Reason::deadline;
                failed.awaitingAOutput = true;
                retryPanel.display (failed);
                if (! retry || retry->getTooltip() != i18n::tr ("Comparison timed out. Waiting for normal DAW output."))
                    throw std::runtime_error ("Windows APP timeout is not a normal DAW return");
                failed.awaitingAOutput = false;
                retryPanel.display (failed);
                if (retry->getTooltip() != i18n::tr ("Comparison timed out. Start playback.") + " " + i18n::tr ("Choose the app again and match levels anew.") || retry->getTitle() != i18n::tr ("APP: %1").replace ("%1", i18n::tr ("Choose the app again and match levels anew.")))
                    throw std::runtime_error ("after DAW return the Windows reminder is to play and choose again");
            }
       #endif
        for (const auto kind : {reference_ui::AppEntry::Reason::closed,
                                reference_ui::AppEntry::Reason::windowsOutputInvalidated})
        {
            Snapshot failed; failed.twoMix = true;
            failed.phase = Phase::unavailable; failed.reason = kind;
            retryPanel.display (failed);
            if (! retry || ! retry->isEnabled() || retry->getTitle() != i18n::tr ("APP: %1").replace ("%1", i18n::tr ("Choose the app again and match levels anew.")))
                throw std::runtime_error ("APP close and detached device both retain an accessible retry action");
        }
       #if JUCE_MAC
        if (app_compare::appCaptureOsSupported())
            for (const auto language : { i18n::Language::english, i18n::Language::japanese })
            {
                const i18n::ScopedLanguage localized (language);
                Snapshot expired; expired.twoMix = true; expired.phase = Phase::unavailable;
                expired.reason = reference_ui::AppEntry::Reason::deadline;
                expired.awaitingAOutput = true;
                retryPanel.display (expired);
                if (! retry || retry->getTooltip() != i18n::tr ("Comparison timed out. Waiting for normal DAW output."))
                    throw std::runtime_error ("Mac expired route distinguishes unverified output recovery");
                expired.awaitingAOutput = false;
                retryPanel.display (expired);
                if (! retry->isEnabled() || retry->getTooltip() != i18n::tr ("Comparison timed out. Wait for DAW playback to return.") + " " + i18n::tr ("Choose the app again and match levels anew.") || retry->getTitle() != i18n::tr ("APP: %1").replace ("%1", i18n::tr ("Choose the app again and match levels anew.")))
                    throw std::runtime_error ("Mac expired route provides explicit reselection only"); if (expired.hostLive = true, retryPanel.display (expired); retry->getTooltip() != i18n::tr ("Comparison timed out.") + " " + i18n::tr ("Choose the app again and match levels anew.")) throw std::runtime_error ("Mac expired route blames a playing DAW");
            }
       #endif
        Snapshot ending; ending.phase = Phase::unavailable;
        ending.reason = reference_ui::AppEntry::Reason::outputDeviceChanged;
        ending.awaitingAOutput = true;
        retryPanel.display (ending);
        auto* daw = retryPanel.findChildWithID ("reference-app-daw");
        if (! daw || daw->getTitle() != hypha::i18n::tr ("Wait for normal DAW output before comparing again."))
            throw std::runtime_error ("APP explains unverified native output recovery separately from source choice");
        ending.awaitingAOutput = false;
        retryPanel.display (ending);
        if (daw->getTitle() == hypha::i18n::tr ("Wait for normal DAW output before comparing again."))
            throw std::runtime_error ("APP clears recovery guidance only after matching processor evidence");
    }
   #if ! defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
    {
        auto sample = view;
        sample.selectedPid = 333;
        using Volume = app_compare::PostAppSnapshot::DirectVolume;
        const auto draw = [&] (float shortfall, float peak = 0.f, bool app = true, Volume volume = Volume::none) {
            sample.directVolume = volume;
            sample.matchShortfallDb = shortfall;
            sample.peakShortfallDb = peak;
            sample.hearingApp = app;
            // A panel of its own each time (the last reduction is held for a while), given the facts as the editor gives them.
            reference_ui::AppEntry panel; panel.setSize (300, 172);
            panel.display (sample, app_compare::appProtectionFacts (sample));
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
        const char* bad = ! equal (edge, normal) ? "edge is not normal" : ! equal (away, awayWithout) ? "away changed"
            : equal (peaks, normal) ? "peaks = normal" : equal (both, peaks) ? "both = peaks" : equal (both, partial) ? "both = partial" : nullptr;
        if (bad != nullptr) throw std::runtime_error (std::string ("APP current peak loss or initial shortfall confused: ") + bad);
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
    view.hearingApp = false; save ("04-daw");
    view = {}; view.phase = Phase::unavailable; view.reason = app_compare::PostHelperLifecycle::Reason::permission;
    view.hostLive = true; view.dawSignal = true; // APP refused, the DAW still supplies A
    save ("05-unavailable");
    view = {}; view.phase = Phase::idle; view.twoMix = false; view.hostLive = view.dawSignal = true; // TRACK never hands off to APP
    save ("06-track");
    const juce::String why ("APP works in 2MIX / Choose 2MIX above"); auto* side = dynamic_cast<juce::Button*> (entry.findChildWithID ("reference-app-app"));
    if (! side || side->isEnabled() || unavailable::reasonAt (side) != why || side->getTooltip() != i18n::tr (why)) throw std::runtime_error ("TRACK: APP side says why");
}
inline void verifyReplacementNotice()
{
    using View = app_compare::PostAppSnapshot;
    using Reason = app_compare::PostHelperLifecycle::Reason;
    for (const auto language : {i18n::Language::english, i18n::Language::japanese})
    {
        const i18n::ScopedLanguage localized (language);
        reference_ui::AppEntry panel;
        panel.setSize (300, 180);
        View view;
        view.generation = 1; view.phase = View::Phase::listening;
        view.hostLive = true; view.matchPercent = 100;
        panel.display (view);
        auto* button = dynamic_cast<juce::Button*> (panel.findChildWithID ("reference-app-app"));
        if (! button || ! button->isEnabled()) throw std::runtime_error ("APP notice setup");
        const auto original = button->getTitle();
        for (auto reason : {Reason::appListFailed, Reason::noEligibleAppListed, Reason::closed, Reason::startFailure})
        {
            view.replacementFailure = reason;
            panel.display (view);
            const auto* key = app_compare::replacementFailureKey (reason);
            if (! key || ! button->isEnabled() || ! button->getTooltip().startsWith (i18n::tr (key))
                || (language == i18n::Language::japanese && i18n::tr (key) == key))
                throw std::runtime_error ("APP replacement notice missing or selection lost");
        }
        view.replacementFailure = Reason::none;
        panel.display (view);
        if (button->getTitle() != original) throw std::runtime_error ("APP stale replacement notice");
        verifyVolumeDescription (panel, *button);
    }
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
    std::uint64_t seq = 0, ns = 100; AppJoinModel join;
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
        std::array<float, frames> l {}, r {}, value {};
        const float input = (seq & 1) ? a : -a;
        l.fill (input); r.fill (input);
        float* out[] { l.data(), r.data() };
        const bool wrote = join.block (input, silentApp ? 0.f : (seq & 1) ? .125f : -.125f, heard, value.data(), frames);
        if (route.render (out, 2, frames, 48000, ns, { true, false, false, false, false, 0 }, [] {}) != wrote)
            throw std::runtime_error ("APP interrupted output");
        for (int i = 0; i < frames; ++i)
            if (std::abs (l[i] - value[i]) > 0.0001f || std::abs (r[i] - value[i]) > 0.0001f)
                throw std::runtime_error ("APP stale gain or changed A");
        if (match.service (route, now) != expected) throw std::runtime_error ("APP interrupted worker result");
    };
    int editor = 0, replacement = 0;
    pending->setReferenceViewPresented (true, &editor);
    for (int i = 0; i < 1500; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 20) throw std::runtime_error ("APP missing initial pairs");
    now += std::chrono::seconds (61);
    for (int i = 0; i < 150; ++i) send (0.f, false, Status::pending);
    if (route.matchPercent() != 11 || (route.pairedSignals() & 1u) || ! route.appSignal()) // the App is measured anew
        throw std::runtime_error ("APP-only input must advance the APP counter by two ticks");
    for (int i = 0; i < 150; ++i) send (.0625f, false, Status::pending, true);
    if (route.matchPercent() != 12 || ! (route.pairedSignals() & 1u) || route.appSignal())
        throw std::runtime_error ("DAW-only interval did not add two DAW ticks");
    for (int i = 0; i < 750; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 22) throw std::runtime_error ("APP lost valid pairs on pause");
    pending->selectReferenceA (false);
    pending->setReferenceViewPresented (false, &editor);
    for (int i = 0; i < 100; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 22 || ! route.wantsApp()) throw std::runtime_error ("APP hidden partial changed");
    pending->setReferenceViewPresented (true, &replacement);
    pending->setReferenceViewPresented (false, &editor);
    for (int i = 0; i < 750; ++i) send (.0625f, false, Status::pending);
    if (route.matchPercent() != 32) throw std::runtime_error ("APP failed to resume after leaving REF");
    // (d) No refresh, worker turn or callback between the changes: the setter itself cancels the window.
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
    // After the pause the APP counts from zero; its one tick over a quiet DAW replaces 75 paired callbacks.
    for (int i = 1; i < 3751 + ticks - 76; ++i)
    {
        if (i == 3751)
        {
            now += std::chrono::seconds (70);
            // Keep the DAW reference level constant while it finishes first.
            for (int j = 0; j < ticks / 2; ++j) send (.125f, false, Status::pending, true);
            if (route.matchPercent() != 50 || route.appSignal() || ! (route.pairedSignals() & 1u))
                throw std::runtime_error ("DAW must finish independently during APP silence");
            for (int j = 0; j < 75; ++j) send (.125f, false, Status::pending, false, true);
            if (route.matchPercent() != 50 || route.appSignal())
                throw std::runtime_error ("APP nonzero E below absolute gate");
            for (int j = 0; j < 75; ++j) send (.000001f, false, Status::pending);
            if (route.matchPercent() != 50 || (route.pairedSignals() & 1u) || ! route.appSignal())
                throw std::runtime_error ("APP nonzero A below absolute gate");
        }
        send (.125f, false, Status::pending);
    }
    send (.125f, false, Status::matched);
    send (.0625f, true, Status::matched);
    for (int i = 0; i < 749; ++i) send (.0625f, true, Status::matched, true);
    if (! route.appSignal() || ! route.outputSilenced()) throw std::runtime_error ("APP playback prompt before one second");
    send (.0625f, true, Status::matched, true);
    if (route.appSignal() || ! route.wantsApp() || route.matchPercent() != 100 || route.observedOutputEpoch() != epoch)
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
#include "AppCompareRefProcessorRoutingFixture.h"
}
