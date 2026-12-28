#pragma once
#include "../src/HyphaSnapshotSource.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <set>
#include <sstream>
#include <locale>
#include <limits>
#include <optional>
#include "KirinPath2Full22Rows.h"
#include "Path2TransportWitnessControls.h"

namespace path2_quick
{
enum class Fact { integrated, maximumPeak, lra };
struct Fixture { juce::String file; Fact fact; double low, high; bool quick; };
double finiteBound (const juce::String& field)
{
    std::istringstream parser (field.toStdString());
    parser.imbue (std::locale::classic());
    double n = 0.0;
    parser >> n;
    require (! parser.fail() && parser.peek() == std::char_traits<char>::eof()
             && std::isfinite (n), "Path2 finite manifest bound");
    return n;
}
std::vector<Fixture> manifest()
{
    juce::StringArray lines;
    lines.addLines (kirin_path2_full22_rows);
    std::vector<Fixture> out;
    std::set<std::string> files, measureKeys;
    int quickRows = 0, fileRuns = 0;
    juce::String previous;
    for (const auto& line : lines)
    {
        if (line.isEmpty()) continue;
        juce::StringArray cols;
        cols.addTokens (line, "\t", {});
        require (cols.size() == 5 && cols[0].endsWith (".wav")
                 && (cols[4] == "quick" || cols[4] == "full"), "Path2 manifest row shape");
        const auto metric = cols[1];
        require (metric == "I" || metric == "MAX TP" || metric == "LRA", "Path2 manifest metric");
        const auto fact = metric == "I" ? Fact::integrated : metric == "MAX TP" ? Fact::maximumPeak : Fact::lra;
        const auto lo = finiteBound (cols[2]), hi = finiteBound (cols[3]);
        require (lo <= hi && measureKeys.insert ((cols[0] + "|" + metric).toStdString()).second,
                 "ordered range and one row per file and metric");
        files.insert (cols[0].toStdString());
        if (previous != cols[0]) { ++fileRuns; previous = cols[0]; }
        const bool quick = cols[4] == "quick";
        if (quick) ++quickRows;
        out.push_back ({ cols[0], fact, lo, hi, quick });
    }
    require (out.size() == 22u && files.size() == 20u && fileRuns == 20 && quickRows == 5,
             "Full 20 files / 22 distinct rows adjacent, Quick 5 rows");
    return out;
}
struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        // Fabricate only the host test input. Do not fabricate the POST stamp, DSP or UI packets.
        PositionInfo position;
        position.setTimeInSamples (frame);
        position.setTimeInSeconds (static_cast<double> (frame) / 48'000.0);
        position.setIsPlaying (playing);
        position.setIsRecording (false);
       #if KIRIN_HYPHA_PRESENTATION_CLOCK
        // Reproduce the VST3 input flag introduced by N116, not the processor's verdict.
        position.setKirinVst3StopContextPresent (true); position.setKirinVst3TransportContextPresent (true);
       #endif
        return position;
    }
    std::int64_t frame = 0;
    bool playing = true;
};
juce::StringArray cell (const hypha::observatory::View& view,
                       const hypha::text_style::ShownTextLog& paint, juce::StringRef help)
{
    juce::StringArray out;
    for (int i = 0; i < paint.texts().size(); ++i)
    {
        const auto box = paint.areas()[static_cast<size_t> (i)];
        if (box.isEmpty()) continue;
        if (! view.metricHelpAt (box.getCentre().roundToInt()).contains (help)) continue;
        // The large figure writes S and LRA in one line, "LRA 10.0 LU": the name, the reading, the rest.
        const auto& text = paint.texts()[i];
        const auto name = text.upToFirstOccurrenceOf (" ", false, false);
        const auto rest = text.fromFirstOccurrenceOf (" ", false, false).trim();
        if ((name != "S" && name != "LRA") || rest.isEmpty()) { out.add (text); continue; }
        out.add (name);
        out.add (rest.upToFirstOccurrenceOf (" ", false, false));
        if (const auto tail = rest.fromFirstOccurrenceOf (" ", false, false).trim(); tail.isNotEmpty()) out.add (tail);
    }
    return out;
}
bool isNotExact (const juce::String& token)
{
    return token == "---" || token == juce::String::fromUTF8 (u8"—")
        || token.containsIgnoreCase ("Preparing") || token.containsIgnoreCase ("So far")
        || token.contains (" s left") || token.contains ("Under 60 s")
        || token.containsIgnoreCase ("or above") || token.containsChar (0x2265)
        || token.contains (juce::String::fromUTF8 (u8"準備"))
        || token.contains (juce::String::fromUTF8 (u8"暫定"))
        || token.contains (juce::String::fromUTF8 (u8"以上"));
}
std::optional<double> paintedExactValue (const juce::StringArray& tokens)
{
    std::optional<double> result;
    for (const auto& token : tokens)
    {
        if (isNotExact (token)) return {};
        std::istringstream parser (token.replaceCharacter (0x2212, '-').toStdString());
        parser.imbue (std::locale::classic());
        double value = 0.;
        if (parser >> value; ! parser.fail() && parser.peek() == std::char_traits<char>::eof()
                             && std::isfinite (value))
        {
            if (result) return {}; // no choice among two conflicting/nested readings
            result = value;
        }
    }
    return result;
}
bool exactRawWithin (double value, double lo, double hi) noexcept
{
    return std::isfinite (value) && value >= lo && value <= hi;
}
bool stoppedSourceComplete (const KirinMeterSessionV2& scope, std::uint64_t source) noexcept
{
    return source != 0
        && scope.session.generation != 0 && scope.session.measurement_epoch != 0
        && scope.session.active_frames == source && scope.session.observed_frames == source
        && scope.processed_frames == source && scope.pending_frames == 0
        && scope.summary_status == KIRIN_SESSION_SUMMARY_COMPLETE;
}

void requireExactReadingControls()
{
    KirinMeterSessionV2 coverage {};
    coverage.session.generation = coverage.session.measurement_epoch = 1;
    coverage.session.active_frames = coverage.session.observed_frames = 960;
    coverage.processed_frames = 480;
    coverage.pending_frames = 480;
    require (! stoppedSourceComplete (coverage, 960), "paused is not proof of drained worker");
    coverage.summary_status = KIRIN_SESSION_SUMMARY_COMPLETE;
    coverage.pending_frames = 0;
    require (! stoppedSourceComplete (coverage, 960), "reported complete may only be a drained prefix");
    coverage.processed_frames = 960;
    require (stoppedSourceComplete (coverage, 960), "same complete source frames qualify");
    coverage.session.measurement_epoch = 0;
    require (! stoppedSourceComplete (coverage, 960), "unassociated pause cannot qualify");
    const auto jp = [] (const char* text) { return juce::String::fromUTF8 (text); };
    const juce::String numeric { "-23.0" };
    const auto score = paintedExactValue ({ "I", "LUFS", numeric });
    require (score && *score == -23.0, "real narrow numeric token accepted");
    require (exactRawWithin (-23.1, -23.1, -22.9) && exactRawWithin (-22.9, -23.1, -22.9),
             "the official limits are inclusive");
    require (! exactRawWithin (-23.149, -23.1, -22.9) && ! exactRawWithin (-22.851, -23.1, -22.9),
             "rounding to an acceptable tenth cannot turn a raw miss into an EBU pass");
    require (! exactRawWithin (2.59, 2.6, 3.2) && ! exactRawWithin (3.21, 2.6, 3.2),
             "asymmetric true-peak bounds are not symmetric around nominal");
    require (! exactRawWithin (std::numeric_limits<double>::quiet_NaN(), -23.1, -22.9),
             "a missing raw measurement cannot be scored");
    for (const auto& unavailable : { jp (u8"暫定"), jp (u8"準備中"), jp (u8"—"),
                                     jp (u8"以上"), jp (u8"≥0.0"), juce::String ("So far"),
                                     juce::String ("57 s left"), juce::String ("Under 60 s"), juce::String ("---") })
        require (! paintedExactValue ({ "LU", numeric, unavailable }), "unavailable/partial never scored");
    require (! paintedExactValue ({ "LUFS", "-23.0", "-22.9" }), "ambiguous capture never scored");
    {
        juce::Image image (juce::Image::ARGB, 240, 90, true);
        juce::Graphics g (image);
        hypha::text_style::ShownTextLog log;
        const auto font = hypha::monoFont (hypha::presentation::defaultContext(),
                                          hypha::typography::TextRole::primaryValue);
        hypha::drawTabularText (g, font, "-23.0", { 0.f, 0.f, 200.f, 28.f }, juce::Justification::centred);
        hypha::drawTabularText (g, font, "---", { 0.f, 29.f, 200.f, 28.f }, juce::Justification::centred);
        require (log.texts().size() == 2 && log.texts()[0] == "-23.0" && log.texts()[1] == "---"
                 && ! log.areas()[0].isEmpty(), "real tabular draw contributes one text token per painted value");
        hypha::drawTabularText (g, font, "-900.0", { 0.f, 60.f, 1.f, 20.f }, juce::Justification::centred);
        require (log.texts().size() == 2, "a clipped value is not valid paint evidence");
    }
}

void runOne (juce::AudioFormatManager& formats, juce::ZipFile& archive,
             const Fixture* first, const Fixture* last)
{
    require (first != last, "Path2 group is not empty");
    std::cout << "Path2 POST begin " << first->file << std::endl;
    const int index = archive.getIndexOfFileName (first->file);
    require (index >= 0, "Path2 specimen exact archive entry");
    const auto* entry = archive.getEntry (index);
    require (entry != nullptr && entry->uncompressedSize > 44
             && entry->uncompressedSize <= 80 * 1024 * 1024, "bounded fixture byte length");
    const auto stream = std::unique_ptr<juce::InputStream> (archive.createStreamForEntry (index));
    require (stream != nullptr, "Path2 fixture ZIP stream");
    juce::MemoryBlock bytes;
    stream->readIntoMemoryBlock (bytes, static_cast<int> (entry->uncompressedSize));
    require (bytes.getSize() == static_cast<size_t> (entry->uncompressedSize), "full unaltered member read");
    const auto reader = std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (
        std::make_unique<juce::MemoryInputStream> (bytes, false)));
    require (reader != nullptr && reader->sampleRate == 48'000.0 && reader->numChannels == 2
             && reader->lengthInSamples > 0, "original stereo 48 kHz waveform only");
    Transport host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto post = std::make_unique<KirinHyphaProcessorBase> (KirinHyphaProcessorBase::Role::Post);
    // The fixture is the host: a stereo source does not negotiate plug-in buses.
    auto layout = post->getBusesLayout();
    require (layout.inputBuses.size() == 1 && layout.outputBuses.size() == 1,
             "Path2 POST fixture expects one main input and output bus");
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
    layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    require (post->setBusesLayout (layout), "Path2 simulated VST3 host negotiates stereo POST");
    const auto accepted = post->getBusesLayout();
    require (accepted.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
             && accepted.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
             && post->getTotalNumInputChannels() == 2 && post->getTotalNumOutputChannels() == 2,
             "Path2 POST actual stereo readback before prepare");
    post->setPlayHead (&host);
    constexpr int block = 480;
    hypha::tests::prepareFixtureProcessor (*post, reader->sampleRate, block);
    require (post->resetMeterSession(), "real Meter Session RESET succeeds");
    juce::AudioBuffer<float> audio (2, block);
    juce::MidiBuffer midi;
    // Feed the actual native input in bounded bursts. The fixture has no DAW
    // wall-clock scheduler: letting it race hundreds of callbacks ahead of
    // the worker can drop input, even if the drained prefix says pending=0.
    // Never replay missing audio or score a prefix. Check the real ingress
    // watermark periodically and require exact whole-file coverage at Stop.
    constexpr int checkpointBlocks = 20; // 200 ms at the pinned 48 kHz / 480 frames
    int batch = 0;
    while (host.frame < reader->lengthInSamples)
    {
        const int count = static_cast<int> (juce::jmin<std::int64_t> (
            block, reader->lengthInSamples - host.frame));
        audio.setSize (2, count, false, false, true);
        require (reader->read (&audio, 0, count, host.frame, true, true), "all original samples through POST");
        post->processBlock (audio, midi);
        host.frame += count;
        if (++batch == checkpointBlocks && host.frame < reader->lengthInSamples)
        {
            batch = 0;
            KirinMeterSessionV2 running {};
            const auto waitUntil = juce::Time::getMillisecondCounterHiRes() + 30'000.0;
            const auto checkpoint = static_cast<std::uint64_t> (host.frame);
            bool acknowledged = false;
            do {
                acknowledged = hypha::snapshots::Source (*post).session (running) == KIRIN_SNAPSHOT_SUCCESS
                    && running.session.observed_frames == checkpoint;
                if (! acknowledged) juce::Thread::yield();
            } while (! acknowledged && juce::Time::getMillisecondCounterHiRes() < waitUntil);
            std::cout << "Path2 active ingress " << checkpoint << " / observed "
                      << running.session.observed_frames << " / active "
                      << running.session.active_frames << std::endl;
            require (acknowledged, "Path2 fixture could not confirm the submitted active ingress checkpoint");
        }
    }
    require (host.frame == reader->lengthInSamples && ! post->hasFreshHostStopForMaximumPeak(),
             "played exact file length; playing context cannot witness Stop");

    // A stopped host idle callback is not appended to the playback as extra audio.
    host.playing = false;
    audio.setSize (2, block, false, false, true);
    audio.clear();
    auto frame = std::make_unique<KirinObservatoryFrame>();
    KirinMeterSessionV2 scope {};
    const auto submitted = static_cast<std::uint64_t> (reader->lengthInSamples);
    bool coherent = false;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 30'000.0;
    do
    {
        post->processBlock (audio, midi);
        if (post->pollObservatoryFrame (*frame)
            && hypha::snapshots::Source (*post).session (scope) == KIRIN_SNAPSHOT_SUCCESS
            && frame->signal_state == KIRIN_SIGNAL_STATE_INACTIVE
            && frame->meter.state == KIRIN_METER_SESSION_PAUSED
            && scope.session.state == KIRIN_METER_SESSION_PAUSED
            && scope.session.generation == frame->meter.generation
            && scope.session.measurement_epoch == frame->meter.measurement_epoch
            && scope.session.observed_frames == frame->meter.observed_frames
            && scope.session.active_frames == frame->meter.active_frames
            && stoppedSourceComplete (scope, submitted))
        {
            coherent = true;
            break;
        }
        juce::Thread::yield();
    } while (juce::Time::getMillisecondCounterHiRes() < deadline);
    // Emit the last observed counters even on timeout; it is not a metric score.
    std::cout << "frames " << host.frame << " / observed " << scope.session.observed_frames
              << " / active " << scope.session.active_frames << " / processed " << scope.processed_frames
              << " / pending " << scope.pending_frames
              << " / session " << scope.session.generation << " / epoch " << scope.session.measurement_epoch
              << " / summary " << static_cast<unsigned> (scope.summary_status) << std::endl;
    require (coherent, "correct paused generation must actually drain the complete file within the fixed bound");
    require (post->hasFreshHostStopForMaximumPeak(), "simulated realtime VST3 sends explicit Stop");

    const auto wide = hypha::observatory::sizePresets.back();
    auto view = std::make_unique<hypha::observatory::View> (hypha::observatory::Role::post);
    using namespace hypha::observatory;
    view->setSize (wide.width, wide.height);
    view->setVisible (true);
    view->setDomain (Domain::level);
    view->setTarget (ObservationTarget::absolute);
    view->setMeterContext (hypha::meter_context::MeterContext::twoMix);
    view->setLevelNumericInterval (0.0);
    view->onStoppedMaximumHost = [&post] { return post->hasFreshHostStopForMaximumPeak(); };
    view->setObservatoryFrame (*frame, true);
    view->setSessionCoverage (scope);
    juce::Image image (juce::Image::ARGB, wide.width, wide.height, true);
    juce::Graphics graphics (image);
    hypha::text_style::ShownTextLog log;
    // The GUI work is before a fresh simulated callback: no arbitrary sleep to make a stale proof pass.
    post->processBlock (audio, midi);
    view->paintEntireComponent (graphics, true);

    const auto m = cell (*view, log, "Momentary loudness (M)");
    const auto s = cell (*view, log, "Short-term loudness (S)");
    // The I cell is found by its hover words, which say how I counts since B-12886.
    const auto i = cell (*view, log, "I counts playback in the order heard");
    const auto lra = cell (*view, log, "Loudness range (LRA)");
    const auto maxTp = cell (*view, log, "Highest true peak (MAX TP)");
    const auto written = [] (const juce::StringArray& values) { return values.joinIntoString ("|"); };
    std::cout << "stopped M " << written (m) << " / S " << written (s)
              << " / I " << written (i) << " / LRA " << written (lra)
              << " / MAX TP " << written (maxTp) << std::endl;
    // Diagnostics only, emitted even if the current M/S paint precondition or the
    // whole-file ingress fence fails. A row counts only at PATH2_FIXED_ROW below.
    for (auto* specimen = first; specimen != last; ++specimen)
    {
        const auto expected = specimen->fact;
        const auto* metric = expected == Fact::integrated ? "I" : expected == Fact::maximumPeak ? "MAX TP" : "LRA";
        const auto& tokens = expected == Fact::integrated ? i : expected == Fact::maximumPeak ? maxTp : lra;
        std::cout << "PATH2_PRECHECK_ONLY\t" << specimen->file << '\t' << metric
                  << '\t' << specimen->low << '\t' << specimen->high << '\t' << submitted
                  << '\t' << scope.session.active_frames << '\t' << scope.session.observed_frames
                  << '\t' << scope.processed_frames << '\t' << scope.pending_frames
                  << '\t' << scope.session.generation << '\t' << scope.session.measurement_epoch
                  << '\t' << written (tokens) << std::endl;
    }
    const auto stoppedUnavailable = [] (const juce::StringArray& cell, const char* label) {
        // Accept the current renderer's dash and the earlier three-hyphen
        // spelling. A missing paint or a numeric token still fails.
        const bool dash = cell.contains ("---") || cell.contains (juce::String::fromUTF8 (u8"—"));
        for (const auto& token : cell)
            if (paintedExactValue (juce::StringArray { token })) return false;
        const auto large = juce::String::fromUTF8 (u8"● LUFS-") + label; // "● LUFS-M  Max −23.0"
        for (const auto& token : cell)
            if (token == label || token.startsWith (large)) return dash;
        return false;
    };
    require (stoppedUnavailable (m, "M") && stoppedUnavailable (s, "S"),
             "current, not maximum, M/S has no official stopped target and is explicitly unavailable");
    // A drained worker may report no pending frames for the sample blocks it
    // actually received. That is not evidence it received the complete WAV.
    require (scope.session.active_frames == submitted && scope.session.observed_frames == submitted,
             "Path2 incomplete ingress: processed or pending for an accepted prefix is not a whole-file score");
    require (scope.processed_frames == submitted && scope.pending_frames == 0
             && scope.summary_status == KIRIN_SESSION_SUMMARY_COMPLETE,
             "Path2 whole-file pause must settle real EBU input and may not fabricate a TIME observation");
    bool checkPendingPeak = false;
    // A file's rows are accepted together, after both positive and negative
    // witnesses. A crashed test or required-label failure cannot leave a
    // scored prefix for the second rule on the same stopped file.
    std::ostringstream fixedRows;
    fixedRows.imbue (std::locale::classic());
    std::ostringstream rawRows;
    rawRows.imbue (std::locale::classic());
    const auto& unroundedSummary = view->cumulativeMeterForDisplay();
    for (auto* specimen = first; specimen != last; ++specimen)
    {
        require (specimen->file == first->file, "one file per reset and stopped snapshot");
        const auto expected = specimen->fact;
        const auto& shown = expected == Fact::integrated ? i : expected == Fact::maximumPeak ? maxTp : lra;
        const auto* unit = expected == Fact::integrated ? "LUFS" : expected == Fact::maximumPeak ? "dBTP" : "LU";
        // 60 秒未満の LRA は、単位の場所に「Under 60 s」を出す。
        require (shown.contains (unit) || (expected == Fact::lra && submitted < 60u * 48'000u),
                 "required metric has ordinary unit, not below/above scope");
        // The screen keeps LRA back until 60 s of input (N1838). The official range of a shorter
        // file is checked before the FFI hides it (kirin_measure ebu_v05_reference).
        if (expected == Fact::lra && submitted < 60u * 48'000u)
        {
            const juce::String waiting ("Under 60 s");
            require (shown.contains (waiting), "a stopped LRA under 60 s says so");
            for (const auto& token : shown)
                require (token == "LRA" || token == waiting || token == juce::String::fromUTF8 (u8"—"),
                         "LRA under 60 s paints no number");
            require (std::isnan (unroundedSummary.lra), "LRA under 60 s is not handed to the screen");
            fixedRows << "PATH2_LRA_HELD_ROW\t" << specimen->file << '\t' << submitted << '\n';
            continue;
        }
        if (expected == Fact::maximumPeak)
        {
            require (view->stoppedMaximumCoverage().has_value(), "exact MAX TP needs fresh stopped peak proof");
            require (view->sessionMaximumBoundText().isEmpty(), "required MAX TP is not a lower bound");
        }
        if (expected == Fact::integrated)
            require (! view->sessionSummaryPending(), "required I uses completed input, not prefix");
        if (expected == Fact::lra && view->sessionSummaryPending())
        {
            // A warm-up state can paint a finite stopped LRA for the processed
            // prefix. It is not a whole-file score without the same-run no-new-window proof.
            require (view->stoppedLoudnessCoverage(), "required LRA is not a processed prefix");
            auto witnessed = std::move (view->onStoppedMaximumHost);
            view->onStoppedMaximumHost = {};
            require (! view->stoppedLoudnessCoverage(), "unwitnessed LRA tail is not exact");
            view->onStoppedMaximumHost = std::move (witnessed);
        }
        const auto numeric = paintedExactValue (shown);
        require (numeric && *numeric >= specimen->low && *numeric <= specimen->high,
                 "required metric must have one finite painted reading in range, no provisional label");
        const auto* fact = expected == Fact::integrated ? "I" : expected == Fact::maximumPeak ? "MAX TP" : "LRA";
        const auto raw = expected == Fact::integrated ? unroundedSummary.lufs_i
            : expected == Fact::lra ? unroundedSummary.lra
            : view->stoppedMaximumCoverage().value_or (std::numeric_limits<double>::quiet_NaN());
        require (exactRawWithin (raw, specimen->low, specimen->high),
                 "rounded display cannot hide raw value outside the official interval");
        require (std::abs (raw - *numeric) <= 0.0500001, "painted tenth corresponds to the same unrounded fact");
        rawRows << "PATH2_RAW_ROW\t" << specimen->file << '\t' << fact << '\t' << juce::String (raw, 12)
                << '\t' << unit << '\t' << scope.session.generation << '\t' << scope.session.measurement_epoch << '\n';
        fixedRows << "PATH2_FIXED_ROW\t" << specimen->file << '\t' << fact << '\t'
                  << juce::String (*numeric, 9) << '\t' << unit << '\t'
                  << specimen->low << '\t' << specimen->high << '\t'
                  << scope.session.generation << '\t' << scope.session.measurement_epoch << '\t'
                  << scope.processed_frames << '\t' << scope.pending_frames << '\n';
        checkPendingPeak |= expected == Fact::maximumPeak;
    }
    if (checkPendingPeak)
    {
        // Mandatory even when all input has drained. Without current stop proof,
        // a completed loudness summary must not authorize an exact maximum.
        view->onStoppedMaximumHost = {};
        require (! view->stoppedMaximumCoverage() && view->sessionMaximumBoundText().isNotEmpty(),
                 "unwitnessed tail cannot masquerade as an exact peak");
    }
    post->setPlayHead (nullptr);
    post->releaseResources();
    std::cout << "PATH2_STOPPED_FILE\t" << first->file << '\t' << (last - first)
              << '\t' << submitted << '\t' << scope.session.observed_frames << '\t' << scope.session.active_frames
              << '\t' << scope.processed_frames << '\t' << scope.pending_frames
              << '\t' << scope.session.generation << '\t' << scope.session.measurement_epoch << '\n'
              << fixedRows.str() << rawRows.str() << std::flush;
}
int run (bool full = false)
{
    requireExactReadingControls();
    hypha::tests::verifyPath2TransportWitnessControls ([] (bool pass, const char* message) { require (pass, message); });
    const auto pinned = "9cc500b4df83f7c21855c74dce795ef5209a752bf884253ae57d0ce512efb062";
    const auto configured = juce::SystemStats::getEnvironmentVariable ("KIRIN_EBU_TEST_SET_ZIP", {});
    const auto fixture = configured.isNotEmpty() ? juce::File (configured)
        : juce::File::getSpecialLocation (juce::File::userHomeDirectory)
            .getChildFile ("KirinValidation/EBU-loudness-v05/ebu-loudness-test-set-v05.zip");
    if (configured.isEmpty() && ! fixture.existsAsFile())
    {
        if (juce::SystemStats::getEnvironmentVariable ("KIRIN_REQUIRE_PATH2_PROOF", {}) == "1")
        {
            std::cerr << "REQUIRED Path2 proof missing: authorized pinned EBU v05 archive not present\n";
            return EXIT_FAILURE;
        }
        std::cout << "SKIP: pinned EBU v05 archive absent; no Path2 UI result\n";
        return 77;
    }
    require (fixture.existsAsFile() && juce::SHA256 (fixture).toHexString() == pinned,
             "official EBU v05 exact agreed SHA-256; no download or unpinned input");
    juce::ZipFile archive (fixture);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto entries = manifest();
    std::vector<Fixture> selected;
    for (const auto& row : entries)
        if (full || row.quick) selected.push_back (row);
    for (const auto* start = selected.data(); start != selected.data() + selected.size();)
    {
        auto* stop = start + 1;
        while (stop != selected.data() + selected.size() && stop->file == start->file) ++stop;
        runOne (formats, archive, start, stop);
        start = stop;
    }
    // An overall score also needs this exact endpoint and test exit status.
    std::cout << "PATH2_FIXED_COMPLETE\t" << (full ? "FULL" : "QUICK")
              << '\t' << (full ? 20 : 5) << '\t' << selected.size() << '\n';
    std::cout << "Path2 " << (full ? "Full: 20 files / 22" : "Quick: 5")
              << " specified painting checks OK with SIMULATED clock, not a DAW result\n";
    return EXIT_SUCCESS;
}
}
