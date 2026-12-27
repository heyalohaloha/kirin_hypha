// Included by MeasurePanelCheck.h: Auto card numeric result origin cases.
inline void verifyAutoCardSources()
{
    using ::require;
    using namespace measure_face;
    using namespace signal_product;
    AutoSnapshot a; std::vector<FloorUse> floor;
    HostEvidence host {}; host.rate = 48000; host.buffer = 128; host.wrapper = 2;
    const auto add = [&] (std::uint32_t kind, std::uint32_t ordinal, double peak, double value, std::uint32_t qualifier) {
        NativeResult p {};
        p.session = 10; p.ordinal = ordinal; p.plan = 100 + ordinal;
        p.receipt = 200 + ordinal; p.frames = 65536; p.digest[0] = 1;
        p.count = kind == 15 ? 6 : 3; p.total = 10; p.measured = ordinal;
        p.peak = peak; p.hz = 1000.; p.value = p.low = p.high = value;
        p.kind = kind; p.qualifier = qualifier; p.levels[0][2] = 20000.;
        KIRIN_REQUIRE (appendAuto (a, p, host, floor));
    };
    // Low coherence alone is not proof of distortion, and the row says only what was seen.
    add (13, 1, -18., 0.8182, 1);
    KIRIN_REQUIRE (a.rows[1].state == "LOW COHERENCE");
    a = {};
    // A step whose final value is near zero says so instead of a percentage.
    {
        NativeResult gone {};
        gone.session = 11; gone.ordinal = 1; gone.plan = 111; gone.receipt = 211;
        gone.frames = host.rate; gone.digest[0] = 1; gone.count = 3; gone.total = 10;
        gone.measured = 1; gone.missing = 1; gone.peak = -12.; gone.kind = 20; gone.qualifier = 2;
        AutoSnapshot step;
        KIRIN_REQUIRE (appendAuto (step, gone, host, floor));
        KIRIN_REQUIRE (step.rows[2].state == "FINAL NEAR ZERO" && step.rows[2].reading.isEmpty());
    }
    // Two arrivals or differing takes show the range, never one delay.
    for (const std::uint32_t qualifier : { 1u, 2u })
    {
        NativeResult sync {};
        sync.session = 12; sync.ordinal = 1; sync.plan = 121; sync.receipt = 221;
        sync.frames = 4096; sync.digest[0] = 1; sync.count = 3; sync.total = 10; sync.measured = 1;
        sync.peak = -60.; sync.kind = 10; sync.qualifier = qualifier;
        sync.value = 347.; sync.low = 300.; sync.high = 395.;
        AutoSnapshot delay;
        KIRIN_REQUIRE (appendAuto (delay, sync, host, floor));
        KIRIN_REQUIRE (delay.rows[0].reading == "300.00 ... 395.00 samples"
                       && delay.rows[0].state == (qualifier == 1 ? "VARYING" : "Two arrivals"));
    }
    add (14, 1, -18., -2.16, 1);
    KIRIN_REQUIRE (! a.rows[5].origin.valid() && ! a.rows[5].reading.endsWith (" dB"));
    add (16, 2, -18., -1.54, 1);
    const auto loudness = a.rows[5].origin;
    const auto reading = a.rows[5].reading;
    // A malformed next receipt must not become the last visible amplitude.
    {
        NativeResult bad {};
        bad.session = 10; bad.ordinal = 3; bad.plan = 103; bad.receipt = 203;
        bad.frames = 65536; bad.count = 3; bad.total = 10; bad.measured = 3;
        bad.peak = -18.; bad.digest[0] = 1; bad.kind = 13; bad.qualifier = 4;
        bad.value = bad.low = bad.high = 0.5;
        const auto prior = a.rows[1];
        const auto count = a.points.size();
        KIRIN_REQUIRE (! appendAuto (a, bad, host, floor));
        KIRIN_REQUIRE (a.rows[1].origin == prior.origin && a.rows[1].reading == prior.reading
                       && a.rows[1].state == prior.state && a.points.size() == count && a.measured == 2);
    }
    add (17, 3, -18., -1.83, 1);
    KIRIN_REQUIRE (loudness.ordinal == 2 && reading == "-1.54 LU");
    KIRIN_REQUIRE (a.rows[5].origin == loudness && a.rows[5].reading == reading);
    const auto* peak = a.lookup ({ 10, 3 });
    KIRIN_REQUIRE (peak && peak->selection.recipeCode == 17 && peak->delta == -1.83);

    add (15, 4, -1.50, -2.20, 0);
    KIRIN_REQUIRE (a.rows[1].displayOnlySummary() && a.rows[1].reading == "-2.20 dB"
                   && ! a.lookup (a.rows[1].origin));
    add (27, 5, -18., -64.95, 1);
    add (28, 6, -6., -40.71, 1);
    add (11, 7, 0., -2.50, 4);
    KIRIN_REQUIRE (a.rows[3].reading.startsWith ("THD OUT OF RANGE"));
    auto corrected = a;
    const auto expose = +[] (const AutoSnapshot&, SignalSnapshot&) {};
    corrected.stage = SessionStage::complete; corrected.revision = 1;
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].origin.ordinal == 6 && corrected.rows[3].reading == "-40.71 dB"
                   && corrected.rows[3].state == "THD -6 dBFS");
    corrected = a; corrected.stage = SessionStage::complete; corrected.revision = 1;
    corrected.points[4].levelFocus = 4; // Out-of-range result cannot displace the -18 dBFS witness.
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].origin.ordinal == 5 && corrected.rows[3].reading == "-64.95 dB");
    corrected = a; corrected.stage = SessionStage::complete; corrected.revision = 1;
    corrected.points[4].selection.origin.run = 11; // Another run is never backfilled.
    corrected.points[3].trial = 0;
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].reading == a.rows[3].reading && ! corrected.rows[3].origin.valid());

    // A last-100-ms advisory is visible but has neither a replay nor a fit point.
    NativeResult tail {};
    tail.session = 10; tail.ordinal = 8; tail.plan = 108; tail.receipt = 208;
    tail.frames = host.rate; tail.digest[0] = 1; tail.count = 3;
    tail.kind = 18; tail.qualifier = 3; tail.total = 10; tail.measured = 7; tail.missing = 1;
    tail.peak = tail.measuredInput = -18.; tail.hz = 1000.;
    tail.low = -21.1; tail.high = -21.0; tail.value = -6.030;
    KIRIN_REQUIRE (appendAuto (a, tail, host, floor));
    KIRIN_REQUIRE (a.rows[2].state == "STILL MOVING" && a.rows[2].reading == "-6.030 dB"
                   && a.rows[2].displayOnlySummary() && ! a.rows[2].origin.valid());
    KIRIN_REQUIRE (a.measured == 7 && ! a.lookup ({ 10, 8 }) && ! a.compressorEstimate);

    tail.ordinal = 9; tail.plan = 109; tail.receipt = 209; tail.qualifier = 2; tail.missing = 2;
    KIRIN_REQUIRE (appendAuto (a, tail, host, floor));
    KIRIN_REQUIRE (a.rows[2].state == "TAIL UNREAD" && a.rows[2].reading.isEmpty()
                   && ! a.rows[2].displayOnlySummary() && a.measured == 7 && ! a.lookup ({ 10, 9 }));
}
// A continued list that goes back: the rows it measures again leave first.
inline void verifyAutoRewind()
{
    using ::require;
    using namespace measure_face;
    using namespace signal_product;
    AutoSnapshot a; std::vector<FloorUse> floor;
    HostEvidence host {}; host.rate = 48000; host.buffer = 128; host.wrapper = 2;
    const auto add = [&] (std::uint32_t kind, std::uint32_t ordinal, std::uint32_t gaps) {
        NativeResult p {};
        p.session = 10; p.ordinal = ordinal; p.plan = 100 + ordinal;
        p.receipt = 200 + ordinal; p.frames = 65536; p.digest[0] = 1;
        p.count = 3; p.total = 10; p.measured = ordinal; p.gaps = gaps;
        p.peak = -18.; p.hz = 1000.; p.value = p.low = p.high = -1.5;
        p.kind = kind; p.qualifier = 1; p.levels[0][2] = 20000.;
        return appendAuto (a, p, host, floor);
    };
    KIRIN_REQUIRE (add (14, 2, 0) && add (16, 3, 0) && add (17, 4, 0));
    floor.push_back ({ { 10, 4 }, 204 });
    // Back to the third item: it and what followed are replaced, the second stays.
    KIRIN_REQUIRE (add (16, 3, 0));
    KIRIN_REQUIRE (a.measured == 3 && a.lastOrdinal == 3 && floor.empty() && ! a.lookup ({ 10, 4 }));
    KIRIN_REQUIRE (a.lookup ({ 10, 2 }) && a.lookup ({ 10, 3 }));
    KIRIN_REQUIRE (a.status == "CHECKING");
    KIRIN_REQUIRE (add (17, 2, 1u << 31));
    KIRIN_REQUIRE (a.points.size() == 1 && a.status == "Measuring again from the start.");
}

// An item that was sent and could not be read (ResultPoint kind 48) is shown as not
// measured, never as a value, and the list goes on. It adds nothing to `measured`.
inline void verifyAutoUnreadItem()
{
    using ::require;
    using namespace measure_face;
    using namespace signal_product;
    AutoSnapshot a; std::vector<FloorUse> floor;
    HostEvidence host {}; host.rate = 48000; host.buffer = 128; host.wrapper = 2;
    const auto item = [&] (std::uint32_t kind, std::uint32_t ordinal, std::uint32_t measured,
                           std::uint32_t missing, std::uint32_t qualifier) {
        NativeResult p {};
        p.session = 10; p.ordinal = ordinal; p.plan = 100 + ordinal; p.receipt = 200 + ordinal;
        p.frames = 65536; p.digest[0] = 1; p.count = 3; p.total = 10;
        p.measured = measured; p.missing = missing; p.peak = -18.; p.hz = 1000.;
        p.value = p.low = p.high = -1.5; p.kind = kind; p.qualifier = qualifier; p.levels[0][2] = 20000.;
        return appendAuto (a, p, host, floor);
    };
    KIRIN_REQUIRE (item (16, 1, 1, 0, 1));
    const auto points = a.points.size();
    KIRIN_REQUIRE (item (48, 2, 1, 1, 4));
    KIRIN_REQUIRE (a.rows[4].state == "NOT MEASURED" && a.rows[4].reading.isEmpty() && ! a.rows[4].origin.valid());
    KIRIN_REQUIRE (a.points.size() == points && a.measured == 1); // nothing to plot or replay
    KIRIN_REQUIRE (item (17, 3, 2, 1, 1));
}

// A level point with a reason shows the range or nothing: no one number on the
// row, on the chart, or in what is copied from the chart.
inline void verifyAutoLevelReasons()
{
    using ::require;
    using namespace measure_face;
    using namespace signal_product;
    AutoSnapshot a; std::vector<FloorUse> floor;
    HostEvidence host {}; host.rate = 48000; host.buffer = 128; host.wrapper = 2;
    const auto add = [&] (std::uint32_t ordinal, double hz, double state, double value, double low, double high) {
        NativeResult p {};
        p.session = 10; p.ordinal = ordinal; p.plan = 500;
        p.receipt = 200 + ordinal; p.frames = 65536; p.digest[0] = 1; p.count = 3; p.total = 10;
        p.measured = ordinal; p.peak = -18.; p.hz = hz; p.measuredInput = -18.;
        p.value = value; p.low = low; p.high = high; p.kind = 11; p.qualifier = 4;
        p.levels[0][2] = 20000.; p.levels[2][4] = state;
        KIRIN_REQUIRE (appendAuto (a, p, host, floor));
    };
    add (1, 1000., 0., -3., -3., -3.);
    add (2, 1250., 5., 0., -3.2, -2.9);
    KIRIN_REQUIRE (a.rows[1].reading == "-3.20 ... -2.90 dB"
                   && a.rows[1].state == "The level has not settled.");
    const auto* settling = a.lookup ({ 10, 2 });
    KIRIN_REQUIRE (settling && settling->varying);
    a.revision = 1;
    SignalSnapshot chart; chart.selection = settling->selection;
    measured::levelGrid (a, chart, *settling);
    KIRIN_REQUIRE (! chart.results.empty());
    const auto& bin = chart.results.front().bins.back();
    KIRIN_REQUIRE (! bin.post && ! bin.delta && ! bin.pre
                   && bin.missingReason == "The level has not settled.");
    add (3, 1600., 8., 0., 0., 0.);
    KIRIN_REQUIRE (a.rows[1].reading.isEmpty() && ! a.rows[1].origin.valid()
                   && a.rows[1].state == "Noise prevents a reliable single value.");
    const auto* noisy = a.lookup ({ 10, 3 });
    KIRIN_REQUIRE (! noisy || ! noisy->selectable());
}
