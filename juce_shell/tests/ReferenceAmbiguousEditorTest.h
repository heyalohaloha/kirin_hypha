#pragma once
#include "InitialSourcePhaseWait.h"
#include "../src/reference_audition/ReferenceSourceSnapshot.h"
#include "../src/reference_audition/ReferencePinnedSource.h"
#include "../src/reference_audition/ReferenceVerifiedReader.h"

namespace hypha::tests::editor_product
{
inline juce::File editorOpenSource, editorOpenSaved;
inline std::atomic<bool> editorOpenClaimed { false }, editorOpenFailed { false };
// The flag is raised only after the move, so the test never restores a file the hook has not moved yet.
inline void failEditorSourceOpen (const ref::RuntimeSource& source)
{
    if (source.absolutePath != editorOpenSource.getFullPathName() || editorOpenClaimed.exchange (true)) return;
    require (editorOpenSource.moveFileTo (editorOpenSaved), "make only the real fixture open unavailable after verification");
    editorOpenFailed.store (true);
    InitialSourcePhaseWait::notify();
}
// B keeps its registered file so another role cannot consume C's injected open failure.
inline juce::File writeInitialCheckSource (const juce::File& root, const OneSongLibrary& song)
{
    const auto file = root.getChildFile ("check.wav");
    require (root.getChildFile (song.fileName).copyFileTo (file), "C owns a distinct source file");
    const auto hash = juce::SHA256 (file).toHexString(), pcm = juce::String::repeatedString ("7", 64);
    auto source = makeRuntimeV2Source (file, hash, pcm);
    source["audio"].getDynamicObject()->setProperty ("total_sample_frames", static_cast<juce::int64> (480000));
    addRuntimeV2MeasurementSummary (source, song.integratedLufs, song.truePeakDbtp);
    auto preset = bindRuntimeV2PresetToSource ("88888888-8888-4888-8888-888888888883", "99999999-9999-4999-8999-999999999993",
        stageRuntimeV2Artifact (root, "sources", source), hash, pcm);
    auto* object = preset.getDynamicObject();
    object->setProperty ("format", "kirin_hypha_reference_library_preset"); object->setProperty ("version", "1.0");
    object->removeProperty ("work_id"); object->removeProperty ("source_preset_artifact");
    preset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
    require (writeJson (root.getChildFile ("library/manifest.json"), libraryManifest (root, preset, 1)), "publish C's distinct source");
    return file;
}
inline void verifyInitialSourceRecoveryFromEditor (const juce::File& sandbox)
{
    InitialSourcePhaseWait phases;
    for (int failure = 0; failure < 5; ++failure)
    for (const bool stopped : { false, true })
    for (const bool cancel : { false, true })
    {
        if (failure < 2 && !stopped) continue;
        std::cerr << "initial source editor case=" << failure << " stopped=" << stopped << " cancel=" << cancel << std::endl;
        const bool storageFailure = failure > 0;
        const auto root = sandbox.getChildFile ("initial-editor-" + juce::String (failure)
            + juce::String (stopped ? 1 : 0) + juce::String (cancel ? 1 : 0));
        OneSongLibrary song;
        song.frequencyHz = 1500.0; song.integratedLufs = -26.7; song.truePeakDbtp = -26.0;
        song.fileName = "source.wav";
        writeOneSongLibrary (root, song);
        const auto file = writeInitialCheckSource (root, song), saved = root.getChildFile ("saved.wav");
        // A real volume can gain space between setup and opening C. Keep the
        // temporary volume below the copy threshold until the rig is destroyed.
        struct Reset
        {
            const juce::int64 previousFreeBytes;
            ~Reset()
            {
                ref::revision_detail::sourceReaderOpenHookForTest.store (nullptr);
                ref::revision_detail::sourcePageOpenHookForTest.store (nullptr);
                ref::revision_detail::sourceInitialFormatOpenHookForTest.store (nullptr);
                ref::revision_detail::snapshotFreeBytesForTest.store (previousFreeBytes);
            }
        } reset { ref::revision_detail::snapshotFreeBytesForTest.exchange (storageFailure ? 0 : -1) };
        if (!storageFailure) require (file.moveFileTo (saved), "remove the real source before its first verification");
        if (failure >= 2)
        {
            editorOpenSource = file; editorOpenSaved = saved; editorOpenClaimed.store (false); editorOpenFailed.store (false);
            if (failure == 2) ref::revision_detail::sourceReaderOpenHookForTest.store (&failEditorSourceOpen);
            else if (failure == 3) ref::revision_detail::sourcePageOpenHookForTest.store (&failEditorSourceOpen);
            else ref::revision_detail::sourceInitialFormatOpenHookForTest.store (&failEditorSourceOpen);
        }
        ref::RuntimeV2Repository::setTransportRootForTesting (root);
        ScopedChainTimingStorage preferences (root);
        NoticeRig r;
        r.clock.playing = !stopped; r.expectOrdinaryAudio = false;
        r.post->refreshLicenseForUserAction();
        r.editor->addToDesktop (juce::ComponentPeer::windowIsTemporary);
        require (r.editor->getPeer() != nullptr && r.editor->isShowing(), "initial source uses a native Reference surface");
        r.view().onDomainChange (observatory::Domain::reference);
        const bool verifyAt200 = failure == 1 && stopped && !cancel;
        if (verifyAt200) r.editor->setSize (600, 400);
        auto due = std::chrono::steady_clock::now();
        const auto period = std::chrono::nanoseconds (512LL * 1'000'000'000LL / 48000);
        std::uint64_t callbackCount = 0;
        const auto advance = [&] { r.block(); ++callbackCount; due += period; };
        // The due time only paces actual audio callbacks, never proves a source state.
        const auto feed = [&] {
            advance();
            while (std::chrono::steady_clock::now() < due)
                phases.waitAfter (phases.sequence(), due);
        };
        const auto wait = [&] (auto predicate) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (60);
            while (std::chrono::steady_clock::now() < deadline)
            {
                const auto observed = phases.sequence(); // before predicate: no lost publication
                if (predicate()) return std::chrono::steady_clock::now() < deadline;
                const auto now = std::chrono::steady_clock::now();
                if (now >= deadline) return false;
                if (now >= due) advance();
                else phases.waitAfter (observed, std::min (due, deadline));
            }
            return false;
        };
        require (wait ([&] {
            const auto state = r.post->referenceAuditionSnapshot();
            // A worker publication is not an audio callback: wait for the actual transport too.
            if (state.transportPlaying != !stopped) return false;
            if (failure >= 2 && !editorOpenFailed.load()) return false;
            // A failed open first reads as revalidating and then as read_failed once the retry finds no file;
            // the held press treats both alike, so a slow host may stop at either.
            const auto code = state.checkSelection ? state.checkSelection->rejectionCode : juce::String();
            return failure == 1 ? state.checkReady
                : code == "reference_source_read_failed" || (failure >= 2 && code == "reference_source_revalidating");
        }) || [&] {
            // Say where it stopped: the hook, the C selection and its code.
            const auto state = r.post->referenceAuditionSnapshot();
            std::cerr << "initial source wait ended: hook=" << editorOpenFailed.load() << " checkReady=" << state.checkReady
                      << " selection=" << (state.checkSelection ? 1 : 0) << " code="
                      << (state.checkSelection ? state.checkSelection->rejectionCode : juce::String ("-"))
                      << " storage=" << (state.checkSelection ? state.checkSelection->sourceStorageNotice : juce::String ("-")) << std::endl;
            return false; }(), "the shipping processor reaches the actual initial source open boundary");
        (r.editor.get()->*privateMember (NoticeEditorTick {}))();
        const auto* panel = component<reference_ui::Component> (*r.editor);
        std::cerr << "initial source pre-press: panel=" << (panel != nullptr)
                  << " transportPlaying=" << (panel ? int (panel->state().transportPlaying) : -1)
                  << " checkArmable=" << (panel ? int (panel->state().checkArmable) : -1)
                  << " callbacks=" << callbackCount << " expectedPlaying=" << !stopped
                  << " expectedArmable=" << (failure == 1) << std::endl;
        require (panel && panel->state().transportPlaying == !stopped && panel->state().checkArmable == (failure == 1),
                 "the real editor exposes the source state before the press");
        auto* button = dynamic_cast<juce::Button*> (find (*r.editor, "reference-c"));
        require (button != nullptr, "the shipping editor exposes the real C button");
        const auto hostBounds = r.editor->getBounds();
        const auto pressed = r.post->referenceAuditionSnapshot();
        button->onClick();
        if (verifyAt200)
        {
            require (hostBounds.getWidth() == 600 && hostBounds.getHeight() == 400
                     && r.editor->getBounds() == hostBounds, "one C press does not request a resize at 200%");
            r.editor->setBounds (hostBounds); // host retains its 200% bounds before playback.
        }
        feed();
        const auto queued = r.post->referenceAuditionSnapshot();
        if (queued.switchingSlot != 2 && !queued.pendingAudition.waiting() && !queued.bSelected)
        {
            for (const auto* look : { &pressed, &queued })
                std::cerr << (look == &pressed ? "at the press:" : "after it:") << " ready=" << look->checkReady << " armable=" << look->checkArmable
                          << " state=" << (look->checkSelection ? int (look->checkSelection->state) : -1)
                          << " code=" << (look->checkSelection ? look->checkSelection->rejectionCode : juce::String ("-"))
                          << " identity=" << (look->checkSelection ? look->checkSelection->playbackIdentity : juce::String ("-"))
                          << " generation=" << (look->checkSelection ? juce::String (look->checkSelection->selectionGeneration) : "-")
                          << " playing=" << look->transportPlaying << std::endl;
            std::cerr << "C press lost: visible=" << button->isVisible() << " enabled=" << button->isEnabled()
                      << " library=" << panel->state().libraryReceived << " step=" << int (panel->state().checkStep)
                      << " generation=" << (pressed.checkSelection ? juce::String (pressed.checkSelection->selectionGeneration) : "-")
                      << " pending=" << int (queued.pendingAudition.stage) << " reason=" << queued.pendingAudition.reasonCode << std::endl;
        }
        require ((failure == 1 && !stopped && queued.bSelected)
                     || queued.switchingSlot == 2 || (queued.pendingAudition.waiting() && queued.pendingAudition.slot == 2),
                 "the stopped source button reaches the controller and retains its press during the read failure");
        if (cancel)
        {
            if (failure == 0 && stopped) r.view().onDomainChange (observatory::Domain::level);
            else
            {
                auto* a = dynamic_cast<juce::Button*> (find (*r.editor, "reference-a"));
                require (a != nullptr, "the shipping editor exposes A cancellation"); a->onClick();
            }
        }
        ref::revision_detail::sourceReaderOpenHookForTest.store (nullptr);
        ref::revision_detail::sourcePageOpenHookForTest.store (nullptr);
        ref::revision_detail::sourceInitialFormatOpenHookForTest.store (nullptr);
        if (failure != 1) require (saved.moveFileTo (file), "restore the same real source object");
        require (wait ([&] { return r.post->referenceAuditionSnapshot().checkReady; }), "the original selection recovers");
        if (storageFailure)
        {
            const auto recovered = r.post->referenceAuditionSnapshot();
            require (recovered.checkSelection && recovered.checkSelection->sourceStorageNotice == "reference_source_cache_full",
                     "C recovers through verified direct reads while temporary copy space remains unavailable");
        }
        if (stopped) require (r.post->referenceOutputSlot() == 0, "recovery while stopped starts no audio");
        r.clock.playing = true;
        if (!cancel) require (wait ([&] { return r.post->referenceOutputSlot() == 2; }),
                              "playback completes the held request without another press");
        for (int n = 0; n < 8; ++n) feed();
        const auto completed = r.post->referenceAuditionSnapshot();
        if (verifyAt200)
            require (completed.audibleComparisonSlot == 2 && r.editor->getBounds() == hostBounds,
                     "the same 200% press reaches C audio with retained host bounds");
        require (!cancel || (!completed.pendingAudition.waiting() && completed.switchingSlot == 0),
                 "A cancels every pending start after source recovery and live callbacks");
        double power = 0.0, sine = 0.0, cosine = 0.0;
        for (int n = 0; n < 512; ++n)
        {
            const auto out = r.postAudio.getSample (0, n);
            const auto phase = 6.283185307179586 * 1500.0 * n / 48000.0;
            power += out * out; sine += out * std::sin (phase); cosine += out * std::cos (phase);
        }
        const bool referenceHeard = power > 0 && 2 * (sine * sine + cosine * cosine) / (512 * power) > 0.9;
        require (referenceHeard == !cancel && r.post->referenceOutputSlot() == (cancel ? 0 : 2),
                 "the real button's held press reaches actual source PCM; pressing A cancels it");
        if (cancel && failure == 0 && stopped)
        {
            r.view().onDomainChange (observatory::Domain::reference);
            for (int n = 0; n < 8; ++n) feed();
            require (r.post->referenceOutputSlot() == 0 && !r.post->referenceAuditionSnapshot().pendingAudition.waiting(),
                     "leaving REF during a stopped preparation stays cancelled after recovery, playback and return");
        }
        std::cerr << "initial source editor case completed" << std::endl;
    }
}

inline void verifyAmbiguousVersionFromEditor (const juce::File& sandbox)
{
    const auto root = sandbox.getChildFile ("ambiguous-editor");
    require (root.createDirectory().wasOk(), "ambiguous editor fixture directory");
    const auto file = root.getChildFile ("source.wav");
    const auto fixture = makeWholeSongFixture (root, file,
        "22222222-2222-4222-8222-222222222222", "33333333-3333-4333-8333-333333333333", 2, false, true, 18);
    auto preset = bindRuntimeV2WorkVersionPresetToSource (
        "88888888-8888-4888-8888-888888888888", "99999999-9999-4999-8999-999999999999",
        fixture.receipt, juce::SHA256 (file).toHexString(), fixture.pcmHash,
        "22222222-2222-4222-8222-222222222222", "33333333-3333-4333-8333-333333333333", fixture.audio.getNumSamples());
    auto* object = preset.getDynamicObject();
    object->setProperty ("format", "kirin_hypha_reference_library_preset");
    object->setProperty ("version", "1.0");
    object->removeProperty ("work_id"); object->removeProperty ("source_preset_artifact");
    preset["checks"][0]["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "prepared");
    require (writeJson (root.getChildFile ("library/manifest.json"), independentLibraryManifest (root, preset, 1)),
             "ambiguous editor library publication");
    ref::RuntimeV2Repository::setTransportRootForTesting (root);
    ScopedChainTimingStorage preferences (sandbox);
    NoticeRig r;
    r.expectOrdinaryAudio = false;
    r.post->refreshLicenseForUserAction();
    require (r.post->licenseIsOs(), "ambiguous editor has the sandbox license");
    r.editor->addToDesktop (juce::ComponentPeer::windowIsTemporary);
    require (r.editor->getPeer() != nullptr && r.editor->isShowing(), "ambiguous Version uses a native Reference surface");
    r.view().onDomainChange (observatory::Domain::reference);
    auto due = std::chrono::steady_clock::now();
    auto feed = [&] {
        const auto position = static_cast<int> (r.clock.position);
        require (position + 512 <= fixture.audio.getNumSamples(), "fixture playback stays inside the song");
        for (int c = 0; c < 2; ++c)
        {
            r.preAudio.copyFrom (c, 0, fixture.audio, c, position, 512);
            r.postAudio.copyFrom (c, 0, fixture.audio, c, position, 512);
        }
        r.pre->processBlock (r.preAudio, r.midi);
        r.post->processBlock (r.postAudio, r.midi);
        r.wallClock.advanceBlock (512, 48000); r.clock.position += 512;
        (r.post.get()->*privateMember (NoticeProcessorTick {}))();
        (r.editor.get()->*privateMember (NoticeEditorTick {}))();
        // Never faster than real time, and no burst after a slow callback: the workers keep their share.
        due = std::max (due, std::chrono::steady_clock::now()) + std::chrono::nanoseconds (512LL * 1000000000LL / 48000);
        std::this_thread::sleep_until (due);
    };
    for (int n = 0; n < 200 && r.post->referenceAuditionSnapshot().versions.empty(); ++n) feed();
    auto snapshot = r.post->referenceAuditionSnapshot();
    require (! snapshot.versions.empty() && r.post->selectReferenceVersion (snapshot.versions.front().id),
             "select the repeated Version in the shipping processor");
    r.clock.position = 0;
    for (int n = 0; n < 740; ++n)
    {
        snapshot = r.post->referenceAuditionSnapshot();
        if (snapshot.versionSelection && snapshot.versionSelection->rejectionCode == "reference_alignment_ambiguous") break;
        feed();
    }
    snapshot = r.post->referenceAuditionSnapshot();
    if (! snapshot.versionSelection || snapshot.versionSelection->rejectionCode != "reference_alignment_ambiguous")
        std::cerr << "ambiguous editor cursor=" << r.clock.position << " version="
                  << (snapshot.versionSelection ? snapshot.versionSelection->rejectionCode : juce::String ("absent"))
                  << " state=" << static_cast<int> (snapshot.state) << '\n';
    require (snapshot.versionSelection && snapshot.versionSelection->rejectionCode == "reference_alignment_ambiguous",
             "the shipping editor reaches ambiguous alignment");
    (r.editor.get()->*privateMember (NoticeEditorTick {}))();
    auto* button = dynamic_cast<juce::Button*> (find (*r.editor, "reference-b"));
    require (button != nullptr, "the shipping editor has the V button");
    button->onClick();
    (r.post.get()->*privateMember (NoticeProcessorTick {}))();
    const auto* panel = component<reference_ui::Component> (*r.editor);
    if (! r.post->referenceAuditionSnapshot().pendingAudition.waiting())
    {
        const auto& state = panel->state();
        std::cerr << "V click: step=" << static_cast<int> (state.versionStep)
                  << " playing=" << state.transportPlaying << " separate=" << state.separateComparisons
                  << " library=" << state.libraryReceived << " large=" << state.blindLargeScreen
                  << " access=" << static_cast<int> (state.osAccess) << " feedback=" << r.view().feedback() << '\n';
    }
    require (r.post->referenceAuditionSnapshot().pendingAudition.waiting() && r.post->referenceOutputSlot() == 0,
             "pressing V during ambiguity queues it while A remains audible");
    r.clock.position = 48000 * 7;
    for (int n = 0; n < 900 && r.post->referenceOutputSlot() != 1; ++n) feed();
    if (r.post->referenceOutputSlot() != 1)
    {
        const auto last = r.post->referenceAuditionSnapshot();
        std::cerr << "V after distinct passage: cursor=" << r.clock.position
                  << " reason=" << (last.versionSelection ? last.versionSelection->rejectionCode : juce::String ("absent"))
                  << " ready=" << last.versionReady << " pending=" << static_cast<int> (last.pendingAudition.stage)
                  << " pending reason=" << last.pendingAudition.reasonCode << " audible=" << last.audibleComparisonSlot << '\n';
    }
    require (r.post->referenceOutputSlot() == 1, "V becomes audible automatically after a distinct passage aligns");
}
}
