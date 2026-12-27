#pragma once

namespace hypha::tests::reference_control
{
struct MappedPositionTag {};
std::int64_t mappedPositionFor (Runtime&, std::int64_t, MappedPositionTag);
template <auto Member> struct MappedPositionAccess
{
    friend std::int64_t mappedPositionFor (Runtime& r, std::int64_t host, MappedPositionTag)
    { return (r.*Member) (host); }
};
template struct MappedPositionAccess<&Runtime::mappedSourcePosition>;
struct FixturePositionTag {};
void pinFixturePosition (Runtime&, std::int64_t, std::int64_t, FixturePositionTag);
template <auto Lock, auto Generation, auto Host, auto Source> struct FixturePositionAccess
{
    friend void pinFixturePosition (Runtime& r, std::int64_t host, std::int64_t source, FixturePositionTag)
    {
        const juce::ScopedLock lock (r.*Lock);
        (r.*Generation).fetch_add (1, std::memory_order_acq_rel);
        (r.*Host).store (host - source, std::memory_order_relaxed);
        (r.*Source).store (0, std::memory_order_relaxed);
        (r.*Generation).fetch_add (1, std::memory_order_release);
    }
};
template struct FixturePositionAccess<&Runtime::mappingWriteLock, &Runtime::mappingGeneration,
    &Runtime::bHostAnchor, &Runtime::bSourceAnchor>;
struct ReaderTag {};
std::unique_ptr<juce::AudioFormatReader>& readerFor (reference_audition::AudioPages&, ReaderTag);
template <auto Decoder> struct ReaderAccess
{
    friend std::unique_ptr<juce::AudioFormatReader>& readerFor (reference_audition::AudioPages& p, ReaderTag)
    { return (p.*Decoder)->reader; }
};
template struct ReaderAccess<&reference_audition::AudioPages::decode>;
}

class UnreadablePageReader final : public juce::AudioFormatReader
{
public:
    explicit UnreadablePageReader (const juce::AudioFormatReader& source)
        : juce::AudioFormatReader (nullptr, "unreadable fixture")
    {
        sampleRate = source.sampleRate; numChannels = source.numChannels;
        lengthInSamples = source.lengthInSamples; bitsPerSample = 32; usesFloatingPointData = true;
    }
    bool readSamples (int* const*, int, int, juce::int64, int) override { return false; }
};

inline void testReferencePageWaitFailure (
    hypha::tests::reference_control::Comparison& c, hypha::tests::reference_control::Runtime& runtime,
    ref::AudioPages& pages, const juce::File& root, const juce::AudioBuffer<float>& source, int cursor, bool switching, PageWaitChange change)
{
    namespace control = hypha::tests::reference_control;
    const bool outside = change == PageWaitChange::negative || change == PageWaitChange::atEnd
        || change == PageWaitChange::pastEnd;
    const auto position = outside ? change == PageWaitChange::negative ? std::int64_t (-1)
        : pages.lengthInSamples() + (change == PageWaitChange::pastEnd ? 256 : 0) : std::int64_t (cursor);
    const auto previousPosition = control::mappedPositionFor (runtime, cursor, {});
    if (!switching) c.selectA();
    juce::AudioBuffer<float> input (2, 256);
    for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, source, ch, cursor, 256);
    c.observeTransport (cursor, true, true);
    c.observeAInput (input, cursor, true, true, true);
    // Pin a stable published map after a complete, contiguous A observation.
    // The separate seek case exercises the real offset and its interrupted publication.
    // 範囲外で断るのは、内容で確かめた写像の上だけ（確かめる前の推測の写像は testReferencePageWaitBeforeAlignment）。
    if (outside) require (runtime.snapshot().blindEligible, "the boundary fixture refuses only on a map proven by content");
    if (outside) control::pinFixturePosition (runtime, cursor, position, {});
    require (control::mappedPositionFor (runtime, cursor, {}) == position, "the boundary fixture publishes the requested source position");
    if (!switching) c.requestAudition (1, -22, -6);
    c.servicePendingAudition (-22, -6, true, 100.0);
    const auto initial = control::pageIntentFactsFor (c, {});
    const auto print = [&] (const char* phase)
    {
        const auto s = c.snapshot();
        std::cout << "PAGE_WAIT phase=" << phase << " switching=" << switching << " condition=" << int (change)
                  << " position=" << position << " stage=" << int (s.pendingAudition.stage)
                  << " waiting=" << s.pendingAudition.waiting() << " reason=" << s.pendingAudition.reasonCode << std::endl;
    };
    const auto terminal = [&]
    {
        const auto s = c.snapshot(); const auto facts = control::pageIntentFactsFor (c, {});
        require (!s.pendingAudition.waiting() && s.pendingAudition.stage != ref::PendingAuditionView::Stage::none
                     && facts.active == 0 && facts.switchingSlot == 0 && !c.pendingAuditionNeedsService(),
                 "unusable pages consume the ordinary pending intent and switch");
        require (s.pendingAudition.reasonCode.isNotEmpty(), "a terminal page failure preserves its reason");
    };
    if (outside)
    {
        print ("outside"); terminal();
        require (c.snapshot().pendingAudition.reasonCode == "reference_position_outside_source",
                 "a stable position outside V has its own terminal reason");
    }
    else
    {
        require (initial.active != 0 && c.snapshot().pendingAudition.waiting(), "in-range page wait starts armed");
        if (change == PageWaitChange::slowPages)
        {
            c.servicePendingAudition (-22, -6, true, 102.999);
            require (c.snapshot().pendingAudition.reasonCode != "reference_page_wait_slow", "no slow-I/O reason before three seconds");
            c.servicePendingAudition (-22, -6, true, 103.0); print ("three-seconds");
            require (c.snapshot().pendingAudition.reasonCode == "reference_page_wait_slow", "three seconds exposes a page-specific recovery reason");
            for (double now : { 103.001, 160.0 })
            {
                c.servicePendingAudition (-22, -6, true, now);
                const auto facts = control::pageIntentFactsFor (c, {});
                require (c.snapshot().pendingAudition.waiting() && facts.active == initial.active
                             && facts.switchingSlot == initial.switchingSlot,
                         "slow I/O preserves the same choice beyond the display boundary");
            }
            pages.request (cursor); control::servicePages (pages, {});
            c.servicePendingAudition (-22, -6, true, 160.001);
            require (c.snapshot().bSelected, "late refill starts without a second press");
            c.selectA(); return;
        }
        if (change == PageWaitChange::readFailure)
        {
            auto& reader = control::readerFor (pages, {});
            auto original = std::move (reader);
            reader = std::make_unique<UnreadablePageReader> (*original);
            pages.request (cursor);
            for (int attempt = 1; attempt <= 3; ++attempt)
            {
                control::servicePages (pages, {});
                c.servicePendingAudition (-22, -6, true, 100.0 + attempt);
                if (attempt < 3) require (c.snapshot().pendingAudition.waiting(), "isolated read errors remain retryable");
            }
            reader = std::move (original);
            print ("read-failed"); terminal();
            require (c.snapshot().pendingAudition.reasonCode == "reference_audio_read_failed", "repeated decoder failure has a terminal reason");
        }
        else
        {
            const juce::File file (runtime.visualBinding().source->absolutePath);
            require (file.isAChildOf (root), "only an isolated fixture source may be withdrawn");
            const auto held = file.getSiblingFile (file.getFileName() + ".held");
            // Release the stopped fixture decoder before a Windows rename.
            pages.close();
            require (file.moveFileTo (held), "withdraw the fixture source");
            c.servicePendingAudition (-22, -6, true, 101.0);
            const auto waiting = control::pageIntentFactsFor (c, {});
            require (c.snapshot().pendingAudition.waiting() && waiting.active == initial.active
                         && waiting.switchingSlot == initial.switchingSlot,
                     "unavailable source preserves the pending choice");
            require (held.moveFileTo (file), "restore the isolated fixture file");
            const auto restoredSource = runtime.visualBinding().source;
            ref::RuntimeV2SourceRepository verifier (root);
            auto revision = verifier.checkSourceRevision (*restoredSource);
            if (revision.state == ref::SourceRevisionState::revalidate)
            {
                require (ref::revision_detail::service().waitForCompletion (*restoredSource, std::chrono::seconds (30)),
                         "restored source verification completes");
                revision = verifier.checkSourceRevision (*restoredSource);
            }
            require (revision.state == ref::SourceRevisionState::matched, "restored source verifies again");
            require (pages.open (*runtime.visualBinding().source, 48000, 2, false).isEmpty(),
                     "the restored fixture source can be decoded again");
            control::stopPageRefill (pages);
            print ("source-withdrawn");
            pages.request (cursor); control::servicePages (pages, {});
            for (int n = 0; n < 3; ++n) c.servicePendingAudition (-22, -6, true, 102.0 + n);
            require (c.snapshot().bSelected, "restored source starts without another press");
            c.selectA(); return;
        }
    }
    if (outside) control::pinFixturePosition (runtime, cursor, previousPosition, {});
    for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, source, ch, cursor + 256, 256);
    c.observeTransport (cursor + 256, true, true);
    c.observeAInput (input, cursor + 256, true, true, true);
    pages.request (cursor + 256); control::servicePages (pages, {});
    for (int n = 0; n < 3; ++n) c.servicePendingAudition (-22, -6, true, 170.0 + n);
    require (!c.snapshot().bSelected && control::pageIntentFactsFor (c, {}).active == 0,
             "moving back or repairing the reader cannot resurrect a terminal intent");
    c.selectA();
}

// 1.1.54（B-1608）の後退：版を選んだ後、内容で位置を確かめる前に、選んだ時より前の位置から再生して V を押すと、
// 推測の写像（選んだ瞬間の DAW 位置を版の頭に置く）が負になり「PLAYHEAD OUTSIDE VERSION」で押下が消えた。
// 1.1.53 と同じく待ちに入り、位置が合えば押し直し無しで鳴る。確かめた写像で範囲外のときだけ断る（上の outside）。
inline void testReferencePageWaitBeforeAlignment (hypha::tests::reference_control::Comparison& c,
    const juce::File& root, const juce::String& versionId, const juce::AudioBuffer<float>& source)
{
    namespace control = hypha::tests::reference_control;
    const std::int64_t chosenAt = 96000;  // 版を選んだ瞬間の DAW 位置（2 秒）。その後 0 秒から再生し直す。
    c.observeTransport (chosenAt, true, true);
    require (c.selectVersion (versionId), "choose the version while the DAW sits at two seconds");
    c.setPresented (true); control::service (c);
    auto& runtime = control::roleFor (c, { 1 });
    const auto before = runtime.snapshot();
    require (control::mappedPositionFor (runtime, 0, {}) < 0, "the guessed map puts the song start before the version");
    require (! before.blindEligible && before.state == ref::RuntimeState::waiting
                 && before.rejectionCode == "reference_alignment_waiting_for_content",
             "no content alignment exists before the first capture");
    // 押した時の音源の確かめは済ませておく（確かめ直し中なら押下は別の道で待つ）。
    ref::RuntimeV2SourceRepository verifier (root);
    auto revision = verifier.checkSourceRevision (*runtime.visualBinding().source);
    if (revision.state == ref::SourceRevisionState::revalidate)
    {
        require (ref::revision_detail::service().waitForCompletion (*runtime.visualBinding().source, std::chrono::seconds (30)),
                 "the fixture source verification completes");
        revision = verifier.checkSourceRevision (*runtime.visualBinding().source);
    }
    require (revision.state == ref::SourceRevisionState::matched, "the fixture source is verified before the press");
    juce::AudioBuffer<float> input (2, 256), original (2, 256);
    int cursor = 0;
    const auto feed = [&] (bool render)
    {
        for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, source, ch, cursor, 256);
        original.makeCopyOf (input, true);
        c.observeTransport (cursor, true, true);
        c.observeAInput (input, cursor, true, true, true);
        const bool sounded = render && c.renderSelectedB (input, cursor, true, true, true);
        if (! sounded) for (int ch = 0; ch < 2; ++ch)
            require (std::memcmp (input.getReadPointer (ch), original.getReadPointer (ch), 256 * sizeof (float)) == 0,
                     "waiting preserves A bit for bit");
        cursor += 256;
        control::service (c);
        return sounded;
    };
    for (int n = 0; n < 8; ++n) feed (false);
    require (runtime.snapshot().auditionPages != ref::AuditionPageState::outsideSource,
             "a guessed position before the version is unknown, not outside");
    const bool pressed = c.requestAudition (1, -22, -6);
    c.servicePendingAudition (-22, -6, true);
    const auto pending = c.snapshot().pendingAudition;
    std::cout << "PAGE_WAIT phase=before-alignment pressed=" << pressed << " stage=" << int (pending.stage)
              << " waiting=" << pending.waiting() << " reason=" << pending.reasonCode
              << " pages=" << int (runtime.snapshot().auditionPages) << std::endl;
    require (pending.reasonCode != "reference_position_outside_source",
             "a guessed position cannot refuse the press as outside the version");
    require (pressed && pending.waiting(), "V pressed before the alignment waits instead of being dropped");
    bool sounded = false;
    for (int n = 0; n < 2 * 192000 / 256 && ! sounded; ++n)
    {
        c.servicePendingAudition (-22, -6, true);
        sounded = feed (true);
    }
    const auto after = runtime.snapshot();
    std::cout << "PAGE_WAIT phase=aligned eligible=" << after.blindEligible << " sounded=" << sounded
              << " cursor=" << cursor << " position=" << control::mappedPositionFor (runtime, cursor, {}) << std::endl;
    require (after.blindEligible, "the same playback establishes the alignment");
    require (sounded && c.snapshot().bSelected, "the waiting press sounds once V is aligned, without a second press");
    c.selectA();
}
