#pragma once

// Renderer-only synthetic examples. These never consult a recording,
// a DAW, or even the legacy preview-ranges file.
enum class PreviewB318 { none, loopMatched, loopLowerA, followMatched, followOutside };

inline PreviewB318 previewB318Mode (const juce::String& value)
{
    if (value == "loop-matched") return PreviewB318::loopMatched;
    if (value == "loop-lower-a") return PreviewB318::loopLowerA;
    if (value == "follow-matched") return PreviewB318::followMatched;
    if (value == "follow-outside") return PreviewB318::followOutside;
    return PreviewB318::none;
}

inline void previewB318 (hypha::reference_ui::State& state, PreviewB318 scene)
{
    using namespace hypha;
    const bool outside = scene == PreviewB318::followOutside;
    const bool lower = scene == PreviewB318::loopLowerA;
    state.blindPhase = reference_ui::BlindPhase::unavailable;
    state.comparisonSlot = 3;
    state.status.clear();
    state.comparisonMode = "loudness_match";
    state.aAvailable = state.transportPlaying = true;
    state.bSelected = state.audibleHeard = ! outside;
    state.audibleComparisonSlot = outside ? 0 : 3;
    state.referenceReady = state.referenceArmable = ! outside;
    state.referenceStep = outside ? reference_ui::SourceStep::pastSongEnd : reference_ui::SourceStep::ready;
    state.followA = scene == PreviewB318::followMatched || outside;
    state.referenceWraps = ! state.followA;
    state.tracking = reference_audition::TrackingState::fixed;
    state.aWindowLoudness = lower ? -11.8 : -16.1;
    state.wholeSongLoudness = -17.1;
    state.aWindowBlocks = state.aWindowNeededBlocks = state.followA ? 3550 : 100;
    state.appliedGainDb = outside ? 0.0 : 1.0;
    state.songSets = {{"b318-set", "Synthetic Reference Set"}};
    state.songSetId = "b318-set";
    state.songs = {{"b318-1", "Synthetic B 1"}, {"b318-2", "Synthetic B 2"}};
    state.songId = state.songs.front().id;
    if (! outside) state.audibleSongId = state.songId;
    state.targetsEnabled = true;
    state.overlay = {};
    auto spectralA = std::make_shared<reference_audition::KirinSpectrumWindow>();
    spectralA->frames = spectralA->wantedFrames = 100;
    spectralA->balanceDb = { -15.0, -18.0, -24.0, -30.0 };
    state.songFacts.resize (state.songs.size());
    for (size_t i = 0; i < state.songFacts.size(); ++i)
    {
        auto& fact = state.songFacts[i];
        fact.lufsI = -17.1 - static_cast<double> (i);
        fact.prepared = fact.loaded = true;
        fact.part = reference_audition::CuePart::chorus;
        fact.partStartSeconds = 72.0;
        fact.partEndSeconds = 100.0;
    }
    for (int i = 0; i < 64; ++i)
    {
        const double hz = 20.0 * std::pow (1000.0, i / 63.0);
        const auto level = static_cast<float> (-24.0 - 0.55 * i + 3.0 * std::sin (i * 0.18));
        spectralA->centersHz.push_back (hz);
        spectralA->medianDb.push_back (level);
        spectralA->p10Db.push_back (level - 4.0f);
        spectralA->p90Db.push_back (level + 4.0f);
        for (size_t j = 0; j < state.songFacts.size(); ++j)
        {
            auto& fact = state.songFacts[j];
            fact.centersHz.push_back (hz);
            fact.medianDb.push_back (level - 2.0f + static_cast<float> (std::sin (i * 0.22 + static_cast<double> (j)) * 3.0));
        }
    }
    state.aKirin = std::move (spectralA);
    if (lower)
    {
        state.gainLimited = true;
        state.peakShortfallDb = 4.3;
        state.action = {reference_ui::ActionKind::lowerAAndPlay, {3, -4.3, "synthetic-b318", 1, 1}};
        state.actionText = "LOWER A 4.3 dB";
    }
    if (outside)
        state.pendingAudition = {3, reference_audition::PendingAuditionView::Stage::checking,
                                 "reference_follow_past_end"};
}

// Synthetic B examples for the Reference layout comparison; no audio is loaded.
inline void previewRound2 (hypha::reference_ui::State& state)
{
    using namespace hypha;
    const auto scenario = juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_B", {});
    if (scenario.isEmpty()) return;
    state.comparisonSlot = 3;
    state.bSelected = false;
    state.audibleComparisonSlot = 0;
    state.action = {};
    state.actionText.clear();
    state.songSets = { { "set-1", "Reference Set" }, { "set-2", "Alternative" } };
    state.songSetId = "set-1";
    state.songs = { { "song-1", "Song 1" }, { "song-2", "Song 2" } };
    state.songId = "song-1";
    for (int i = 0; i < 2; ++i)
    {
        reference_ui::SongFact fact;
        fact.lufsI = -12.0 - i;
        fact.prepared = fact.loaded = true;
        fact.centersHz = state.cueKirin->centersHz;
        fact.medianDb = state.cueKirin->medianDb;
        for (size_t j = 0; j < fact.medianDb.size(); ++j)
            fact.medianDb[j] += static_cast<float> (i * 1.5 + std::sin (static_cast<double> (j) * 0.11 + i));
        state.songFacts.push_back (std::move (fact));
    }
    for (int i = 0; i < 3; ++i)
    {
        reference_audition::MeasuredTarget target;
        target.id = "target-" + juce::String (i + 1);
        target.name = "Target " + juce::String (i + 1);
        target.spectrum = *state.cueKirin;
        target.integrated = -12.0 - i;
        target.duration = 90.0;
        target.maximumTruePeak = -1.0;
        for (size_t j = 0; j < target.spectrum.medianDb.size(); ++j)
        {
            const auto shift = static_cast<float> (i * -1.2 + 2.5 * std::sin (static_cast<double> (j) * 0.12 + i));
            target.spectrum.medianDb[j] += shift;
            target.spectrum.p10Db[j] += shift;
            target.spectrum.p90Db[j] += shift;
        }
        state.targets.collection.items.push_back (std::move (target));
    }
    state.overlay.all = scenario != "one";
    state.overlay.used = state.overlay.all;
    state.overlay.lines = { { "song-1", 0 }, { "song-2", 1 } };
    if (juce::SystemStats::getEnvironmentVariable ("KIRIN_PREVIEW_NEW_TARGETS", {}) == "1")
        for (int i = 0; i < 3; ++i) state.overlay.lines.push_back ({ "target-" + juce::String (i + 1), i + 2 });
    if (scenario == "one") state.targets.collection.selected = "target-2";
}
