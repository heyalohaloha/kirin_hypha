#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaMetricReferenceZero.h"
#include "../src/HyphaReferenceRuntimeView.h"
#include "../src/HyphaReferenceEmptySetNotice.h"

// A metric face and the REFERENCE page read one set of facts: a source the page calls unusable is never
// PREPARING on the instrument, and one that is still being prepared never becomes UNAVAILABLE.
namespace hypha::tests::metric_reference_state_contract
{
namespace ra = reference_audition;
using metric_needle::Status;
using Check = void (*) (bool, const char*);

inline std::shared_ptr<ra::Snapshot> role (ra::RuntimeState state, const juce::String& code)
{
    auto value = std::make_shared<ra::Snapshot>();
    value->state = state; value->rejectionCode = code;
    value->candidateId = "candidate"; value->candidateName = "Check Song";
    return value;
}

inline ra::Snapshot comparison (std::shared_ptr<const ra::Snapshot> check)
{
    ra::Snapshot runtime;
    runtime.libraryReceived = true; runtime.comparisonSlot = 2;
    runtime.checkSelection = std::move (check);
    return runtime;
}

inline void expectZero (Check check, const ra::Snapshot& runtime, Status status, const char* reason)
{
    const auto scope = juce::String::repeatedString ("a", 64), owner = juce::String::repeatedString ("c", 32);
    for (std::size_t i = 0; i < 3; ++i)
    {
        auto zero = metric_needle::referenceZero (runtime, true, 48000.0, 2, i);
        check (zero.status == status && zero.reason == reason && zero.song == "Check Song", "POST publishes the state and its reason");
        check (std::isnan (zero.median), "no zero is invented");
        // The PRE of the chain reads the same state.
        zero.generation = 1;
        const auto text = metric_needle::SharedMetricZero::encoded (scope, owner, zero, 1700000000000LL);
        const auto read = metric_needle::SharedMetricZero::decoded (scope, zero.face, 48000, 2, text, 1700000000000LL);
        check (read.status == status && read.reason == reason && read.song == "Check Song", "PRE reads the same state and reason");
    }
}

inline void run (Check check)
{
    using State = ra::RuntimeState;
    using Step = reference_ui::SourceStep;
    using Pages = ra::AuditionPageState;
    const auto agrees = [check] (const ra::Snapshot& runtime, const ra::Snapshot& value) {
        const auto step = reference_ui::runtime_view::slotStep (value, true, &runtime);
        const auto told = metric_needle::unmeasured (runtime, value);
        const bool position = step == Step::outsideCue || step == Step::outsideVersion || step == Step::pastSongEnd || step == Step::beforeSongStart;
        // A file that cannot be read now: the page says SOURCE UNAVAILABLE / RETRYING and keeps a press,
        // and the instrument names the same failure.
        const bool retriedRead = value.state == State::waiting && step == Step::retryingSource;
        check ((told.status == Status::unavailable) == ((reference_ui::kindOf (step) == reference_ui::StatusKind::unable && ! position) || retriedRead),
               "the instrument and the REFERENCE page agree on whether the source can be used");
        check (told.status != Status::ready, "no zero without a measurement");
        check (told.status == Status::unavailable ? juce::String (metric_needle::reasonText (told.reason)) != "UNAVAILABLE" : told.reason == "preparing",
               "every state has public words");
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        check (i18n::tr (metric_needle::reasonText (told.reason)) != metric_needle::reasonText (told.reason), "the words are told in Japanese");
    };
    for (const auto* code : { "", "reference_source_unavailable", "reference_cues_empty", "reference_selection_unavailable",
                              "reference_source_revalidating", "reference_source_read_failed", "reference_source_cache_full",
                              "reference_source_copy_failed" })
    { const auto value = role (State::waiting, code); agrees (comparison (value), *value); }
    for (const auto* code : { "source_changed", "reference_source_changed", "reference_source_audio_mismatch", "source_open_failed",
                              "source_decode_failed", "reference_source_open_failed", "reference_source_decode_failed",
                              "channel_layout_unsupported", "reference_source_receipt_rejected", "reference_source_contract_rejected",
                              "reference_preset_rejected", "reference_source_cache_full", "reference_source_copy_failed", "reference_other" })
    { const auto value = role (State::rejected, code); agrees (comparison (value), *value); }
    { const auto value = role (State::verifying, ""); agrees (comparison (value), *value); }
    for (const auto pages : { Pages::positionUnknown, Pages::mappingUnstable, Pages::waiting, Pages::ready, Pages::outsideSource, Pages::readFailed, Pages::sourceUnavailable })
        for (const auto* failure : { "", "reference_source_revalidating", "reference_source_changed", "reference_source_cache_full", "reference_source_open_failed" })
        {
            const auto value = role (State::ready, "");
            value->auditionPages = pages; value->sourceFailureReason = failure;
            agrees (comparison (value), *value);
        }
    reference_ui::State browser;
    browser.separateComparisons = true; browser.comparisonSlot = 3; browser.songSetId = "empty";
    browser.songSets.push_back ({ "empty", "Synthetic set" });
    browser.meterReferenceSong = juce::String::fromUTF8 (u8"基準曲");
    browser.audibleComparisonSlot = 3;
    browser.audibleHeard = true;
    check (reference_ui::emptySongSetNotice (browser).contains (browser.meterReferenceSong)
           && browser.audibleComparisonSlot == 3, "empty B explains unchanged audible basis");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage selected (language);
        const auto whole = language == i18n::Language::english ? u8"No songs in this set. Reference remains “基準曲”."
                                                               : u8"このセットに曲がありません。参考曲は「基準曲」のままです。";
        check (reference_ui::emptySongSetNotice (browser) == juce::String::fromUTF8 (whole), "empty B is one whole sentence in the user's language");
    }
    browser.meterReferenceSong = {};
    browser.audibleHeard = false;
    check (reference_ui::emptySongSetNotice (browser).isNotEmpty(), "empty confirmed B without a basis still explains");
    browser.songSetsIssue = "invalid";
    check (reference_ui::emptySongSetNotice (browser).isEmpty(), "unreadable is not empty");
    browser.songSetsIssue = {}; browser.comparisonSlot = 2;
    check (reference_ui::emptySongSetNotice (browser).isEmpty(), "C does not borrow B's empty message");

    // The song B keeps while another set is on show is looked up in the lists as they are now.
    {
        struct Song { juce::String id, label; };
        struct Set { juce::String id; std::vector<Song> songs; };
        std::vector<Set> sets { { "one", { { "x", "Song X" }, { "y", "Song Y" } } }, { "two", { { "z", "Song Z" } } } };
        const auto kept = [&] (const char* shown, const char* chosen) { return reference_ui::songKeptFromAnotherSet (sets, shown, chosen); };
        check (kept ("two", "x") == "Song X" && kept ("one", "z") == "Song Z", "the other set's song is named");
        check (kept ("one", "x").isEmpty() && kept ("two", "").isEmpty(), "nothing is said of a song of the set on show, or of none");
        sets[0].songs[0].label = "Song renamed"; check (kept ("two", "x") == "Song renamed", "published again under a new name");
        sets[0].songs.erase (sets[0].songs.begin()); check (kept ("two", "x").isEmpty(), "a song that is gone names nothing");
        sets.erase (sets.begin()); check (kept ("two", "y").isEmpty(), "nor does a set that is gone");
    }
    const auto songLabel = juce::String::repeatedString (juce::String::fromUTF8 (u8"長い曲名"), 50);
    const auto clipped = reference_ui::sharedReferenceSongLabel (songLabel, 63);
    check (clipped.endsWith (juce::String::fromUTF8 (u8"…")) && clipped.getNumBytesAsUTF8() <= 63,
           "shared Japanese label is bounded and indicates clipping");
    check (reference_ui::sharedReferenceSongLabel ("Check Song", 63) == "Check Song",
           "ordinary shared labels are unchanged");
    // A04: a prepared entry whose file cannot be read must agree with NOT FOUND.
    expectZero (check, comparison (role (State::waiting, "reference_source_read_failed")), Status::unavailable, "read_failed");
    expectZero (check, comparison (role (State::verifying, "")), Status::measuring, "preparing");
    // A05: a lost progress heartbeat is not proof that the selected source failed.
    auto runtime = comparison (role (State::waiting, "reference_source_unavailable"));
    expectZero (check, runtime, Status::measuring, "preparing"); agrees (runtime, *runtime.checkSelection);
    auto preparation = std::make_shared<ra::RuntimeLibraryPreparation>();
    preparation->songs["candidate"].state = "pending"; preparation->songs["candidate"].step = "measuring";
    runtime.libraryPreparation = preparation;
    expectZero (check, runtime, Status::measuring, "preparing");
    agrees (runtime, *runtime.checkSelection);
    for (const auto advisory : { "ready", "playable" })
    {
        auto earlier = std::make_shared<ra::RuntimeLibraryPreparation> (*preparation);
        earlier->songs["candidate"].state = advisory;
        runtime.libraryPreparation = earlier;
        expectZero (check, runtime, Status::measuring, "preparing"); agrees (runtime, *runtime.checkSelection);
        runtime.libraryPreparation.reset();
        expectZero (check, runtime, Status::measuring, "preparing"); agrees (runtime, *runtime.checkSelection);
        auto accepted = role (State::ready, "");
        accepted->auditionBuffered = true;
        accepted->auditionPages = Pages::ready;
        accepted->selectionGeneration = 42;
        auto publication = std::make_shared<ra::metrics::Publication>();
        auto series = std::make_shared<ra::metrics::SeriesData>();
        series->rate = 48000;
        series->channels = 2;
        publication->state = ra::metrics::Availability::ready;
        publication->selectionGeneration = accepted->selectionGeneration;
        publication->series = series;
        for (auto& cue : publication->cue) cue = { 17.0, 1, true };
        accepted->nativeMetrics = publication;
        const auto received = comparison (accepted);
        check (reference_ui::runtime_view::slotStep (*received.checkSelection, true, &received) == Step::ready,
               "actual accepted source is ready in REFERENCE after the advisory expires");
        const auto zero = metric_needle::referenceZero (received, true, 48000.0, 2, 0);
        check (zero.status == Status::ready && zero.median == 17.0,
               "actual same-generation measurement, not the advisory, supplies the ready meter zero");
    }
    auto failed = std::make_shared<ra::RuntimeLibraryPreparation> (*preparation);
    failed->songs["candidate"].reason = "source_unavailable"; runtime.libraryPreparation = failed;
    expectZero (check, runtime, Status::unavailable, "source_unavailable");
    failed = std::make_shared<ra::RuntimeLibraryPreparation> (*preparation);
    failed->songs["candidate"].reason = "analysis_failed"; runtime.libraryPreparation = failed;
    expectZero (check, runtime, Status::unavailable, "analysis_failed"); agrees (runtime, *runtime.checkSelection);
    auto older = std::make_shared<ra::RuntimeLibraryPreparation>();
    older->songs["old-candidate"] = { "pending", "measuring", "analysis_failed" };
    runtime.libraryPreparation = older;
    expectZero (check, runtime, Status::measuring, "preparing"); agrees (runtime, *runtime.checkSelection);
    expectZero (check, comparison (role (State::verifying, "")), Status::measuring, "preparing");
    expectZero (check, comparison (role (State::rejected, "reference_source_changed")), Status::unavailable, "source_changed");
    // The B song follows the same rule, and an ordinary measurement is unchanged.
    ra::Snapshot song;
    song.libraryReceived = true; song.comparisonSlot = 3; song.selectedSongId = "set/candidate";
    song.referenceSelection = role (State::waiting, "reference_source_unavailable");
    expectZero (check, song, Status::measuring, "preparing");
    song.referenceSelection = role (State::waiting, "reference_source_read_failed");
    expectZero (check, song, Status::unavailable, "read_failed");
    check (metric_needle::unmeasured ({}, *role (State::waiting, "reference_source_unavailable")).status == Status::unavailable,
           "no received library does not become a preparation state");
}
}
