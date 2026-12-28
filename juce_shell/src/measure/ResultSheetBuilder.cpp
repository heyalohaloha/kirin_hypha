// Included after the painters in HyphaMeasurePainter.cpp, whose words and number forms it shares:
// a value reads the same here as on the card or figure it came from.
namespace hypha::measure_face
{
namespace
{
using Kind = ResultSheetData::Kind;
juce::String none() { return "---"; }
juce::String shown (const juce::String& text) { return plot::displaySigns (text); }
juce::String figure (double value, int decimals) { return std::isfinite (value) ? shown (plot::number (value, decimals)) : none(); }
// A difference carries its sign as the screen writes it: +, the minus sign, none for zero.
juce::String difference (double value, int decimals)
{
    if (! std::isfinite (value)) return none();
    const auto amount = figure (std::abs (value), decimals);
    if (! amount.containsAnyOf ("123456789")) return amount;
    return juce::String::fromUTF8 (value > 0. ? "+" : u8"\u2212") + amount;
}
// Whether the results so far can be saved, then what comes next. The list covers the panel,
// so the next step starts with Close; the button it names is on the panel behind.
juce::String savingThen (const ResultRecord& record, bool japanese, const juce::String& next)
{
    return i18n::tr (record.saveable ? "Results so far can be saved." : "Save not available.")
        + (japanese ? juce::String::fromUTF8 (u8"。") : juce::String (" "))
        + i18n::tr ("Press \"Close\" to go back.") + (japanese ? "" : " ") + next;
}
// Why it stopped. The user's own Stop is said too: the screen gives no other reason for it.
juce::String stopReason (unsigned cause, unsigned channels, bool finishedWithGaps, bool japanese)
{
    using Cause = signal_product::wait_cause::Cause;
    if (static_cast<Cause> (cause) == Cause::userStop) return i18n::tr ("You pressed Stop, so measuring stopped part-way.");
    if (cause != 0) return autoEndReason (autoEndKind (static_cast<Cause> (cause)), japanese, channels);
    if (finishedWithGaps) return i18n::tr ("Some items could not be measured. Each one says why.");
    return autoEndReason (AutoEndKind::unknown, japanese, channels);
}
void conditions (ResultSheetData& sheet, const ResultRecord& record, const char* buffer = "Buffer")
{
    static const char* names[] = { "Measured at", "DAW", "Format", "Sample rate", "Buffer" };
    for (int i = 1; i < juce::jmin (5, record.context.size()); ++i)
        if (record.context[i].isNotEmpty())
            sheet.add (Kind::pair, { i18n::tr (i == 4 ? buffer : names[i]), record.context[i] });
}
// Said above the values: they are not from the pair POST has now.
void earlier (ResultSheetData& sheet, const ResultRecord& record)
{
    if (record.earlierPair) sheet.add (Kind::note, { i18n::tr ("Result from an earlier pair") });
}
// Which POST and PRE, and when: at the end of every reading.
void names (ResultSheetData& sheet, const ResultRecord& record)
{
    const auto say = [&sheet] (const juce::String& name, const juce::String& value) {
        if (value.isNotEmpty()) sheet.add (Kind::pair, { name, value }); }; // nothing known: no row
    say ("POST", record.pair[0]);
    say ("PRE", record.pair[1]);
    say (i18n::tr ("Measured at"), record.context[0]);
}
// The conditions an AUTO or SIGNAL plan carries with each of its points.
void planConditions (ResultSheetData& sheet, const ResultRecord& record, const SignalSelection* plan)
{
    ResultRecord known = record;
    while (known.context.size() < 5) known.context.add ({});
    if (plan != nullptr)
    {
        if (plan->host.isNotEmpty()) known.context.set (1, plan->host);
        if (plan->format.isNotEmpty()) known.context.set (2, plan->format);
        if (plan->sampleRate != 0) known.context.set (3, juce::String (plan->sampleRate) + " Hz");
        if (plan->buffer != 0) known.context.set (4, juce::String (plan->buffer) + " samples");
    }
    conditions (sheet, known);
}
void state (ResultSheetData& sheet, const juce::String& words)
{
    if (words.isNotEmpty()) sheet.add (Kind::pair, { i18n::tr ("Status"), shown (words) });
}
// Save result found another reading than the listed one: these are the newer values.
void replaced (ResultSheetData& sheet, const ResultRecord& record)
{
    if (record.reread && record.saveable) sheet.add (Kind::note, { i18n::tr ("The values were updated. Check them, then save.") });
}
}

ResultSheetData soundResultSheet (const ResultRecord& record)
{
    ResultSheetData sheet;
    sheet.title = "SOUND";
    if (record.reread && ! record.saveable) sheet.add (Kind::note, { i18n::tr ("These values can no longer be saved. Play again.") });
    replaced (sheet, record);
    earlier (sheet, record);
    const auto count = juce::jmin (record.sound.count, std::uint32_t (KIRIN_MEASURE_SOUND_POINTS));
    sheet.add (Kind::heading, { i18n::tr ("Measured values") });
    sheet.add (Kind::columns, { i18n::tr ("Seconds before end"), "PRE LUFS-M", "POST LUFS-M",
                                juce::String::fromUTF8 (u8"POST − PRE") + " LU", i18n::tr ("Reason") });
    std::vector<KirinMeasureSoundPoint> points (record.sound.points, record.sound.points + count);
    std::stable_sort (points.begin(), points.end(), [] (const auto& a, const auto& b) {
        return a.seconds_before_cutoff < b.seconds_before_cutoff; });
    for (const auto& p : points)
        sheet.add (Kind::row, { figure (p.seconds_before_cutoff, 1), figure (p.pre_lufs_m, 1),
                                figure (p.post_lufs_m, 1), difference (p.delta_lu, 1),
                                std::isfinite (p.pre_lufs_m) && std::isfinite (p.post_lufs_m) && std::isfinite (p.delta_lu)
                                    ? juce::String() : i18n::tr ("Cannot confirm the difference for the same 400 ms") });
    if (points.empty()) sheet.add (Kind::note, { none() + "  " + i18n::tr ("No measured value") });
    sheet.add (Kind::heading, { i18n::tr ("Conditions") });
    state (sheet, record.status);
    conditions (sheet, record, "Processing block setting"); // the DAW's block, not the device buffer
    sheet.add (Kind::note, { i18n::tr ("LUFS-M (400 ms) of PRE and POST, and their difference. SOUND measures no other item.") });
    names (sheet, record);
    return sheet;
}

ResultSheetData autoResultSheet (const ResultRecord& record)
{
    const auto& a = record.automatic;
    ResultSheetData sheet;
    sheet.title = "AUTO";
    auto words = a.stage == SessionStage::complete ? partialStatusText (a.status) : juce::String();
    const auto missing = a.status.substring (8).upToFirstOccurrenceOf (" ", false, false);
    if (words.isEmpty() && a.stage == SessionStage::complete && a.status.startsWith ("PARTIAL ")
        && missing.isNotEmpty() && missing.containsOnly ("0123456789"))
        words = i18n::tr ("Partial, items missing {count}").replace ("{count}", missing);
    if (words.isEmpty())
        words = i18n::tr (a.stage == SessionStage::complete
            ? (a.status.startsWith ("PARTIAL ") ? "Partial result" : "MEASUREMENT COMPLETE") : "Stopped part-way");
    if (a.stage != SessionStage::complete || a.status.startsWith ("PARTIAL "))
    {   // Right under the title: why, that the results so far are kept, and what to press.
        const bool japanese = i18n::current() == i18n::Language::japanese;
        // A list that reached its end did not stop: a cause noted while its last lease closed is no reason.
        const bool finished = a.stage == SessionStage::complete;
        const unsigned cause = finished ? 0u : unsigned (a.endCause);
        auto kind = cause != 0 ? autoEndKind (static_cast<signal_product::wait_cause::Cause> (cause))
                               : AutoEndKind::userStop;
        const auto reason = stopReason (cause, a.endChannels, finished, japanese);
        if (kind == AutoEndKind::userStop) kind = AutoEndKind::timing; // nothing to check first
        sheet.add (Kind::note, { shown (reason) });
        sheet.add (Kind::note, { savingThen (record, japanese, autoEndNextStep (kind, japanese,
            record.nextButton, record.nextReady, record.nextWhy, a.resumeOnRelease, a.resumable)) });
    }
    replaced (sheet, record);
    earlier (sheet, record);
    sheet.add (Kind::heading, { i18n::tr ("Measured values") });
    sheet.add (Kind::columns, { i18n::tr ("Item"), i18n::tr ("Value"), i18n::tr ("State or reason") });
    for (const auto& entry : a.rows)
    {
        const auto* measured = a.lookup (entry.origin);
        const auto floor = juce::String::fromUTF8 (u8"< \u2212144 dBFS");
        const bool floored = entry.state == floor || entry.state.endsWith (" " + floor);
        const auto state = floored ? entry.state.dropLastCharacters (floor.length()).trimEnd() : entry.state;
        const bool present = entry.presentsReading (measured != nullptr);
        const auto words2 = ! present ? std::optional<card_words::Words> {}
            : entry.title == "STEREO" ? card_words::stereo (a, entry, measured)
            : entry.title == "LOUDNESS" ? card_words::loudness (entry, measured)
            : entry.title == "DISTORTION" ? card_words::distortion (entry)
            : entry.title == "DYNAMICS" ? card_words::dynamics (entry) : card_words::delay (entry, state);
        auto value = ! present ? none() : words2 ? words2->value
            : entry.reading == "-144.49 dBFS or lower" ? i18n::tr (entry.reading) : card_words::relative (entry);
        const bool unread = value.isEmpty() || value == none();
        if (value.isEmpty()) value = none();
        const auto channel = measured && entry.title != "STEREO"
            ? juce::String (measuredChannel (measured->selection.recipeCode, measured->selection.measuredChannels))
            : entry.measuredChannel;
        auto note = state.isEmpty() ? juce::String() : plot::detailStateLabel (state);
        if (words2 && words2->line.isNotEmpty() && words2->line != note)
            note = note.isEmpty() ? words2->line : note + "  " + words2->line;
        if (present && channel.isNotEmpty()) note = note.isEmpty() ? i18n::tr (channel) : i18n::tr (channel) + "  " + note;
        if (floored && present) note << (note.isEmpty() ? "" : "  ") << i18n::tr ("Limit") << " " << floor;
        if ((! present || unread) && note.isEmpty()) note = i18n::tr ("No measured value");
        sheet.add (Kind::row, { plot::inventoryLabel (entry.title), shown (value), shown (note) });
    }
    sheet.add (Kind::heading, { i18n::tr ("Conditions") });
    state (sheet, words);
    planConditions (sheet, record, a.points.empty() ? nullptr : &a.points.front().selection);
    names (sheet, record);
    return sheet;
}

ResultSheetData signalResultSheet (const ResultRecord& record)
{
    const auto& s = record.signal;
    const auto& plan = s.selection;
    const bool japanese = i18n::current() == i18n::Language::japanese;
    ResultSheetData sheet;
    sheet.title = "SIGNAL";
    if (plan.family.isNotEmpty()) sheet.title += "  " + MeasureLayout::displayFamily (plan.family);
    if (s.takeInterrupted || s.endCause != 0)
    {   // As AUTO: right under the title, why, whether the results so far can be saved, what next.
        sheet.add (Kind::note, { shown (stopReason (s.endCause, s.endChannels, false, japanese)) });
        // As AUTO, from the button as it is now; with no button on screen, the page's own step.
        auto kind = s.endCause == 0 ? AutoEndKind::userStop : autoEndKind (static_cast<signal_product::wait_cause::Cause> (s.endCause));
        if (kind == AutoEndKind::userStop) kind = AutoEndKind::timing; // nothing to check first
        // With no button on screen, no button is named: choose the plan, or stop the DAW.
        sheet.add (Kind::note, { savingThen (record, japanese, record.nextButton.isEmpty()
            ? (! plan.usable() ? juce::String::fromUTF8 (MeasureLayout::signalPlanNextStep (false, japanese))
                               : i18n::tr ("Stop the DAW."))
            : record.nextOpensPlan && record.nextReady ? i18n::tr ("Press \"PLAN\" to measure again.")
            : autoEndNextStep (kind, japanese, record.nextButton, record.nextReady, record.nextWhy, false)) });
    }
    replaced (sheet, record);
    earlier (sheet, record);
    sheet.add (Kind::heading, { i18n::tr ("Measured values") });
    // The level difference and THD stand first: the first screen holds them.
    const auto answer = signal_answer::read (s); // a measurement by itself: the values its screen draws
    if (answer)
    {
        sheet.add (Kind::pair, { juce::String::fromUTF8 (u8"POST − PRE"), difference (answer->change, 2) + answer->unit() });
        if (! answer->loudness) sheet.add (Kind::pair, { "THD", shown (answer->distortion) });
    }
    if (s.loudness)
    {
        sheet.add (Kind::pair, { "PRE", figure ((*s.loudness)[0], 2) + " LUFS-M" });
        sheet.add (Kind::pair, { "POST", figure ((*s.loudness)[1], 2) + " LUFS-M" });
    }
    if (answer && ! answer->loudness)
    {
        sheet.add (Kind::pair, { "PRE", figure (answer->sent, 2) + " dBFS" });
        sheet.add (Kind::pair, { "POST", figure (answer->returned(), 2) + " dBFS" });
        sheet.add (Kind::pair, { i18n::tr ("Harmonics measured up to"), figure (answer->top, 1) + " kHz" });
    }
    const bool worded = s.standaloneReceipt != 0 && s.receiptWords.isNotEmpty();
    if (worded && ! answer && ! s.loudness // a tone's orders do not say its THD
        && (s.results.empty() || s.results.front().metric == Metric::harmonicDbc))
        sheet.add (Kind::pair, { i18n::tr ("Value"), shown (plot::localStatus (s.receiptWords)) });
    bool any = s.loudness.has_value() || answer.has_value() || worded;
    for (const auto& series : s.results)
    {
        if (! series.matches (plan) || series.bins.empty()) continue;
        any = true;
        const bool load = series.metric == Metric::load;
        const auto blocks = load ? loadObservedBlocks (series) : 0u;
        const bool few = load && ! loadReportable (blocks); // the figure shows none either
        const bool phase = series.metric == Metric::phaseRad;
        const double factor = phase ? 180. / juce::MathConstants<double>::pi : 1.;
        auto heading = (load && series.reference == "P99" && ! loadTailIsP99 (blocks) ? i18n::tr ("Longest") : series.reference) + "  " + series.band + "  "
                     + (phase ? juce::String::fromUTF8 (u8"°") : series.unit);
        if (series.row)
            heading += "  " + figure (*series.row, 1)
                     + (series.metric == Metric::decay || series.metric == Metric::aliasDbc ? " Hz" : " dBFS");
        sheet.add (Kind::heading, { shown (heading) });
        const auto axis = series.metric == Metric::staticDb ? "INPUT dBFS"
            : series.metric == Metric::envelopeDb || series.metric == Metric::impulse
                || series.metric == Metric::decay || series.metric == Metric::loudness ? "ms"
            : series.metric == Metric::loopback ? "No." : series.metric == Metric::load ? "BLOCK" : "Hz";
        // What each series holds: PRE and POST with their difference, the transfer POST / PRE, or one value.
        const bool paired = plot::isPairedSeries (series);
        const bool transfer = plot::isTransferSeries (series);
        const auto single = transfer ? juce::String ("POST / PRE") : i18n::tr ("Value");
        // PRE and POST are in the heading's unit; a difference of LUFS is LU, of a level dB.
        const auto change = series.unit == "LUFS" ? juce::String ("LU")
            : series.unit.startsWith ("dB") ? juce::String ("dB") : series.unit;
        sheet.add (Kind::columns, paired
            ? juce::StringArray { axis, "PRE", "POST", juce::String::fromUTF8 (u8"POST − PRE ") + change, i18n::tr ("Reason") }
            : juce::StringArray { axis, single, i18n::tr ("Reason") });
        for (const auto& bin : series.bins)
        {
            const bool usable = ! few && bin.coherent && bin.missingReason.isEmpty();
            const auto value = [&] (const std::optional<double>& v, bool change = false) {
                if (! usable || ! v || ! std::isfinite (*v)) return none();
                return change ? difference (*v * factor, 3) : figure (*v * factor, 3); };
            const auto x = figure (bin.x, std::floor (bin.x) == bin.x ? 0 : 2);
            juce::StringArray cells { x };
            if (paired) cells.addArray (juce::StringArray { value (bin.pre), value (bin.post), value (bin.delta, true) });
            else cells.add (value (bin.post, series.metric == Metric::responseDb));
            const bool gap = cells.contains (none());
            // A value that moved is a range, not a gap.
            if (! paired && ! few && bin.low && bin.high && bin.missingReason == "VARYING")
                cells.set (1, figure (*bin.low * factor, 3) + " ... " + figure (*bin.high * factor, 3));
            const auto missing = few ? i18n::tr ("Fewer than 80 measurements")
                : bin.missingReason.isNotEmpty() ? i18n::tr (bin.missingReason)
                : ! usable ? i18n::tr ("NO QUALIFIED RESPONSE")
                : gap ? i18n::tr ("No measured value") : juce::String();
            cells.add (shown (missing));
            sheet.add (Kind::row, cells);
        }
    }
    if (! any) sheet.add (Kind::note, { none() + "  " + i18n::tr ("No measured value") });
    sheet.add (Kind::heading, { i18n::tr ("Conditions") });
    // One "Status" row. The receipt's numbers already stand above as measured values.
    auto words = record.status;
    const bool told = answer || (worded && s.status == s.receiptWords && ! s.loudness
        && (s.results.empty() || s.results.front().metric == Metric::harmonicDbc));
    if (s.status.isNotEmpty() && ! told)
    {
        const auto reason = signalTerminalTranslationKey ({ s.status.toRawUTF8(), s.status.getNumBytesAsUTF8() });
        const auto key = japanese ? reason : signalTerminalEnglishText (reason);
        const auto why = key.empty() ? plot::localStatus (s.status)
            : i18n::tr (juce::String::fromUTF8 (key.data(), int (key.size())))
                  + s.status.substring (int (reason.size()));
        if (why != words)
            words = words.isEmpty() ? why : words + "\n" + why;
    }
    state (sheet, words);
    planConditions (sheet, record, &plan);
    if (plan.repeats != 0) sheet.add (Kind::pair, { i18n::tr ("Repeats"), juce::String (plan.repeats) });
    for (const auto& step : plan.segments)
    {
        auto words = plot::waveName (step.wave);
        if (step.hz > 0.) words += "  " + figure (step.hz, 1) + (step.endHz > step.hz ? " - " + figure (step.endHz, 1) : juce::String()) + " Hz";
        if (step.wave != Wave::silence) words += "  " + figure (step.peakDbfs, 1) + " dBFS";
        words += "  " + juce::String (step.frames) + " samples";
        sheet.add (Kind::pair, { i18n::tr ("Test signal"), words });
    }
    names (sheet, record);
    return sheet;
}
}
