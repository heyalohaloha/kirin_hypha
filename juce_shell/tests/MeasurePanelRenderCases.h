#pragma once

// Included in hypha::tests / MeasurePanelCheck.h.
// Explicit, headless painter export. Never present fixtures in a product editor.
inline void renderMeasurePanels (observatory::View& view)
{
    using ::require;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_PANELS", {});
    const bool profile = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_PAINT_PROFILE", {}) == "1";
    if (output.isEmpty() && ! profile) return;
    const auto root = output.isEmpty() ? juce::File {} : juce::File (output);
    if (output.isNotEmpty()) KIRIN_REQUIRE (root.createDirectory().wasOk());
    view.setSize (900, 600);
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (lang);
        const auto save = [&] (const juce::String& name, std::initializer_list<const char*> axis = {}) {
            view.setSize (899, 600); view.setSize (900, 600);
            for (const auto scale : { 1, 2 })
            {
                juce::Image pixels;
                double firstMs = 0.0;
                {
                    text_style::ShownTextLog shown;
                    const auto before = juce::Time::getMillisecondCounterHiRes();
                    pixels = view.createComponentSnapshot (view.getLocalBounds(), true, float (scale));
                    firstMs = juce::Time::getMillisecondCounterHiRes() - before;
                    if (axis.size() != 0)
                    {
                        // Read the final screen text (after translation and ellipsis),
                        // not the formatter. Exclude the cursor, legend and dB ticks.
                        const auto plot = measure_face::MeasureLayout (
                            measure_face::MeasureLayout::content (view.bodyBounds())).main.reduced (60, 25);
                        auto expected = axis.begin();
                        int right = 0;
                        for (int i = 0; i < shown.texts().size(); ++i)
                        {
                            const auto box = shown.areas()[std::size_t (i)].toNearestInt();
                            if (box.getY() != plot.getBottom() + 3 || box.getWidth() != 62
                                || box.getHeight() != 20 || box.getCentreX() < plot.getX()
                                || box.getCentreX() >= plot.getRight()) continue;
                            KIRIN_REQUIRE (box.getX() >= right && expected != axis.end());
                            KIRIN_REQUIRE (shown.texts()[i] == *expected);
                            right = box.getRight();
                            ++expected;
                        }
                        KIRIN_REQUIRE (expected == axis.end());
                    }
                }
                if (profile)
                {
                    // First in this scene need not be a process-cold cache. Time
                    // capture plus software paint only; never include PNG I/O.
                    double warmMax = 0.0, warmTotal = 0.0;
                    for (int k = 0; k < 8; ++k)
                    {
                        const auto began = juce::Time::getMillisecondCounterHiRes();
                        const auto warm = view.createComponentSnapshot (view.getLocalBounds(), true, float (scale));
                        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - began;
                        KIRIN_REQUIRE (warm.isValid());
                        warmMax = juce::jmax (warmMax, elapsed);
                        warmTotal += elapsed;
                    }
                    std::cout << "MEASURE_RX_PAINT " << name << " scale=" << scale
                              << " pixel=" << pixels.getWidth() << "x" << pixels.getHeight()
                              << " language=" << (lang == i18n::Language::english ? "en" : "ja")
                              << " first_snapshot_ms=" << firstMs
                              << " warm_n=8 warm_avg_ms=" << warmTotal / 8.0
                              << " warm_max_ms=" << warmMax << '\n';
                }
                if (output.isEmpty()) continue;
                const auto file = name + (lang == i18n::Language::english ? "-en-" : "-jp-")
                                  + juce::String (scale) + "x.png";
                juce::FileOutputStream stream (root.getChildFile (file));
                KIRIN_REQUIRE (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk()
                    && juce::PNGImageFormat().writeImageToStream (pixels, stream));
            }
        };
        using namespace measure_face;
        view.setAutoSnapshot ({}); view.setSignalSnapshot ({});
        view.restoreMeasureMode (0);
        view.setMeasurePath (false, false, false);
        view.setSignalControls (0, false);
        save ("01-empty");
        response_hero_cases::render (view, save);
        view.setAutoSnapshot ({});
        // Synthetic geometry is confined to this renderer. No sound or processor involved.
        AutoSnapshot example; example.run = 1; example.revision = 1;
        example.stage = SessionStage::refining;
        for (int j = 0; j <= 20; ++j)
            for (int i = 0; i <= 30; ++i) {
                ObservedPoint p;
                auto& s = p.selection;
                s.origin = { 1, std::uint64_t (1 + i + j * 31) };
                s.plan = s.origin.ordinal; s.sampleRate = 48000; s.buffer = 512;
                s.repeats = 3; s.family = "LEVEL x FREQ";
                const auto hz = juce::jmin (20000., 20. * std::exp2 (i / 3.));
                s.segments = { { Wave::silence, 0., 0., -60., 4800, 0, "L/R" },
                               { Wave::sine, hz, hz, -60. + 3. * j, 24000, 1, "L/R" },
                               { Wave::silence, 0., 0., -60., 14400, 0, "L/R" } };
                s.focus = 1;
                p.measured = p.coherent = i != 7; p.refined = i >= 16 && i <= 19;
                p.delta = std::exp (-0.04 * (i - 17) * (i - 17)) * (0.5 + j * 0.11);
                if (p.measured) ++example.measured;
                if (p.measured && p.refined) ++example.extra;
                if (i == 17 && j == 12)
                    example.rows.push_back ({ "AMPLITUDE", juce::String (p.delta, 2) + " dB", {}, s.origin, {} });
                if (i == 17 && j % 4 == 0)
                    example.rows.push_back ({ juce::String (-60 + 3 * j) + " dBFS",
                        juce::String (p.delta, 2) + " dB", {}, s.origin, {} });
                example.points.push_back (std::move (p));
            }
        example.decided = int (example.points.size());
        auto labels = example;
        labels.rows[0] = { juce::String::fromUTF8 (u8"THD −18 dBFS"), "-57.80 dB", juce::String::fromUTF8 (u8"≤20kHz"), example.rows[0].origin, {} };
        labels.rows[1] = { juce::String::fromUTF8 (u8"THD −6 dBFS"), "-88.90 dB", juce::String::fromUTF8 (u8"≤11025Hz"), example.rows[1].origin, {} };
        labels.rows[4] = { "THD+N", "-57.80 dB", {}, example.rows[4].origin, {} };
        labels.rows[5] = { "NOISE FLOOR", "-120.50 dBFS", {}, example.rows[4].origin, {} };
        labels.rows[2] = { "DISTORTION", "THD -57.80 dB / 20.00 kHz", {}, example.rows[2].origin, {} };
        labels.rows[3] = { "DISTORTION", "THD -51.33 dB 20 Hz - 20.0 kHz", {}, example.rows[3].origin, {} };
        view.setAutoSnapshot (std::move (labels)); save ("09-labels");
        auto* rail = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-results-next"));
        if (rail && rail->isVisible() && rail->isEnabled()) { rail->onClick(); save ("09-detail"); rail->onClick(); }
        auto bounded = example;
        for (auto& entry : bounded.rows) if (entry.title == "AMPLITUDE") entry.state = juce::String::fromUTF8 (u8"STABLE < −144 dBFS");
        view.setAutoSnapshot (std::move (bounded)); save ("08-floor");
        view.setMeasurePath (true, false, true);
        std::uint64_t stopGeneration = 0;
        view.onSignalRequest = [&] (bool start, auto generation, auto) {
            KIRIN_REQUIRE (! start); stopGeneration = generation;
        };
        view.onMeasureRequest = [] (const auto&) { return false; };
        view.setSignalControls (71, false);
        auto finished = example; finished.stage = SessionStage::complete;
        finished.status = "PARTIAL " + juce::String (finished.decided - finished.measured)
                          + "  CPU STATE UNKNOWN  HW UNCALIBRATED";
        view.setAutoSnapshot (finished); save ("01-missing");
        {
            text_style::ShownTextLog shown;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            const auto prefix = lang == i18n::Language::japanese ? juce::String::fromUTF8 (u8"測定済み ") : juce::String ("Measured ");
            const auto expected = prefix + juce::String (finished.measured) + " / " + juce::String (finished.decided);
            KIRIN_REQUIRE (image.isValid() && shown.texts().joinIntoString (" ").contains (expected));
        }
        finished.status = finished.status.replace ("UNKNOWN", "UNKNOWN LOOKAHEAD");
        view.setAutoSnapshot (std::move (finished)); save ("14-missing");
        {
            // The time left is on screen from the press to the last item, including a run
            // whose publications covered two items at once.
            const auto shows = [&] (const juce::String& expected) {
                text_style::ShownTextLog shown;
                return view.createComponentSnapshot (view.getLocalBounds()).isValid()
                    && shown.texts().joinIntoString (" ").contains (expected);
            };
            const bool jp = lang == i18n::Language::japanese;
            const auto minutesLeft = [jp] (int n) {
                return jp ? juce::String::fromUTF8 (u8"残り時間の目安：") + juce::String (n) + juce::String::fromUTF8 (u8"分")
                          : "Estimated time left: " + juce::String (n) + " min";
            };
            AutoSnapshot pressed;
            pressed.stage = SessionStage::measuring;
            pressed.status = juce::String::fromUTF8 (u8"POST MUTE 3 · −40 dBFS");
            view.setAutoSnapshot (pressed); save ("15-time-start");
            KIRIN_REQUIRE (shows (jp ? juce::String::fromUTF8 (u8"残り") : juce::String ("left")));
            auto timed = example;
            timed.stage = SessionStage::measuring;
            timed.autoObservedRun = timed.run;
            timed.status = juce::String::fromUTF8 (u8"POST MUTE 7 · 0 dBFS");
            timed.plannedLeftMs = 230000.0;
            view.setAutoSnapshot (timed); save ("15-time-left");
            KIRIN_REQUIRE (shows (minutesLeft (4)) || shows (jp ? juce::String::fromUTF8 (u8"残り4分") : juce::String ("4 min left")));
            timed.plannedLeftMs = 40000.0;
            view.setAutoSnapshot (timed);
            KIRIN_REQUIRE (shows (jp ? juce::String::fromUTF8 (u8"1分未満") : juce::String ("nder 1 min")));
            timed.stage = SessionStage::stopped;
            view.setAutoSnapshot (timed);
            KIRIN_REQUIRE (! shows (jp ? juce::String::fromUTF8 (u8"残り時間") : juce::String ("time left")));
        }
        auto settled = example;
        settled.stage = SessionStage::complete;
        view.setAutoSnapshot (std::move (example));
        save ("01-progress");
        auto* stop = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-auto-stop"));
        KIRIN_REQUIRE (stop && stop->isVisible() && stop->isEnabled());
        stop->onClick();
        KIRIN_REQUIRE (stopGeneration == 71);
        // A press that spans two takes still stops the run on screen.
        stop->setState (juce::Button::buttonDown);
        view.setSignalControls (72, false, {}, false, 71); // next take of the same series
        stop->setState (juce::Button::buttonNormal);
        stop->onClick();
        KIRIN_REQUIRE (stopGeneration == 71);
        // Held across a different series: the old press never moves to the new one.
        stop->setState (juce::Button::buttonDown);
        view.setSignalControls (81, false);
        stop->onClick();
        KIRIN_REQUIRE (stopGeneration == 71);
        // Disabled or numberless before release: still sent, not dropped in silence.
        view.setSignalControls (91, false);
        stopGeneration = 0;
        stop->setState (juce::Button::buttonNormal); // the press above ended; the next one starts fresh
        stop->setState (juce::Button::buttonDown);
        view.setSignalControls (0, false);
        KIRIN_REQUIRE (stopGeneration == 91);
        view.onSignalRequest = {};
        view.onMeasureRequest = {};
        KIRIN_REQUIRE (! view.selectResult ({ 1, 8 }));
        KIRIN_REQUIRE (! view.selectResult ({ 2, 18 }));
        // While a measurement runs, a result does not take the screen (B-12333 / N1725).
        KIRIN_REQUIRE (! view.selectResult ({ 1, 452 }));
        view.setAutoSnapshot (settled);
        KIRIN_REQUIRE (view.selectResult ({ 1, 452 }));
        // Selecting opens SIGNAL, which drops the previous mode's frame until the next poll.
        view.setAutoSnapshot (std::move (settled));
        KIRIN_REQUIRE (view.measureResponsePresented() && view.selectedSignal().locked
            && view.selectedSignal().plan == 452 && view.selectedSignal().segments[1].peakDbfs == -18.);
        view.setSignalControls (0, false);
        save ("02-plan");
        for (int i = 0; i < 8; ++i) {
            auto* family = view.findChildWithID ("measure-family-" + juce::String (i));
            // 選べる種類だけが並ぶ。固定した計画では、その 1 つが見えて押せない。
            KIRIN_REQUIRE (family && family->isVisible() == (i == 0) && (i != 0 || ! family->isEnabled()));
        }
        SignalSnapshot result;
        result.selection = view.selectedSignal();
        auto choice = result;
        choice.selection.locked = false;
        auto alternative = choice.selection;
        alternative.family = "TIME";
        alternative.plan = 781;
        choice.plans.push_back (alternative);
        view.setSignalSnapshot (choice);
        auto* timeFamily = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-family-0"));
        KIRIN_REQUIRE (timeFamily && timeFamily->isVisible() && timeFamily->isEnabled());
        std::uint64_t prepared = 0;
        int emitted = 0;
        view.onPlanChange = [&] (const SignalSelection& planned) { prepared = planned.plan; };
        view.onMeasureRequest = [&] (const auto&) { ++emitted; return false; };
        timeFamily->onClick();
        KIRIN_REQUIRE (prepared == 781 && emitted == 0 && view.selectedSignal().family == "TIME");
        view.onPlanChange = {};
        view.onMeasureRequest = {};
        result.viewingPlan = false;
        ResultSeries series;
        series.origin = result.selection.origin;
        series.plan = result.selection.plan;
        series.revision = series.trial = 1;
        series.qualified = true;
        series.metric = Metric::phaseRad;
        series.unit = "rad"; series.reference = "RAW"; series.band = "L/R";
        series.focus = 96;
        // Phase of a deterministic one-pole pair at known frequencies, only for headless layout.
        for (int i = 0; i <= 192; ++i) {
            SampleBin bin;
            bin.x = 20. * std::pow (1000., double (i) / 192.);
            const auto transfer = [&] (double pole) { return std::atan (bin.x / 1100.) - std::atan (bin.x / pole); };
            bin.coherent = i < 116 || i > 121;
            if (bin.coherent)
            {
                bin.pre = transfer (1200.); bin.post = transfer (1820.);
                bin.delta = *bin.post - *bin.pre;
                bin.low = *bin.delta - 0.005; bin.high = *bin.delta + 0.005;
            }
            else bin.missingReason = "LOW COHERENCE";
            series.bins.push_back (bin);
        }
        result.results.push_back (series);
        KIRIN_REQUIRE (series.matches (result.selection));
        auto stale = series;
        ++stale.origin.run;
        KIRIN_REQUIRE (! stale.matches (result.selection));
        view.setSignalSnapshot (result);
        save ("03-phase");
        verifyPhaseDeltaHeader (view, result);
        auto pair = result;
        pair.selection.locked = true;
        pair.phaseComparison = pair.selection;
        pair.results.push_back (series);
        KIRIN_REQUIRE (! pair.hasPhasePair());
        auto& other = pair.results.back();
        other.trial = 2;
        for (auto& bin : other.bins)
        {
            if (! bin.coherent) continue;
            bin.pre = std::atan (bin.x / 700.) - std::atan (bin.x / 520.);
            bin.post = std::atan (bin.x / 700.) - std::atan (bin.x / 830.);
            bin.delta = *bin.post - *bin.pre;
            bin.low.reset(); bin.high.reset();
        }
        KIRIN_REQUIRE (pair.hasPhasePair());
        auto incompatible = pair;
        ++incompatible.phaseComparison->sampleRate;
        KIRIN_REQUIRE (! incompatible.hasPhasePair());
        incompatible = pair;
        incompatible.results.back().qualified = false;
        KIRIN_REQUIRE (! incompatible.hasPhasePair());
        incompatible = pair;
        ++incompatible.phaseComparison->calibration;
        KIRIN_REQUIRE (! incompatible.hasPhasePair());
        incompatible = pair;
        ++incompatible.phaseComparison->segments.front().frames;
        KIRIN_REQUIRE (! incompatible.hasPhasePair());
        view.setSignalSnapshot (pair); save ("03b-phase");
        auto& delay = result.results.front(); delay.metric = Metric::delayMs; delay.unit = "ms";
        for (auto& bin : delay.bins)
        {
            if (! bin.coherent) continue;
            // Analytic negative derivative of the one-pole phases used in 03.
            const auto tau = [&] (double pole) {
                return (pole / (pole * pole + bin.x * bin.x) - 1100. / (1100. * 1100. + bin.x * bin.x))
                    * 1000. / juce::MathConstants<double>::twoPi;
            };
            bin.pre = tau (1200.); bin.post = tau (1820.);
            bin.delta = *bin.post - *bin.pre;
            bin.low.reset(); bin.high.reset();
        }
        auto both = result; both.results.insert (both.results.begin(), series);
        view.setSignalSnapshot (both);
        auto* pages = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-results-next"));
        if (pages && pages->isVisible() && pages->isEnabled()) pages->onClick();
        save ("04-delay");
        auto& pulse = result.results.front();
        pulse.metric = Metric::impulse; pulse.unit = "FS";
        ++pulse.revision; pulse.bins.clear(); pulse.focus = 100;
        for (int i = 0; i < 480; ++i) {
            SampleBin bin;
            bin.x = (i - 96) / 48.;
            bin.coherent = true;
            const auto wave = [&] (double t) { return t < 0. ? 0. : std::exp (-t) * std::cos (9. * t); };
            bin.pre = wave (bin.x);
            bin.post = 0.8 * wave (bin.x - 0.06);
            bin.delta = *bin.post - *bin.pre;
            pulse.bins.push_back (bin);
        }
        view.setSignalSnapshot (result); save ("05-impulse");
        auto& curve = result.results.front();
        ++curve.revision; curve.metric = Metric::staticDb; curve.unit = "dBFS"; curve.bins.clear();
        curve.reference = "RMS";
        for (int i = -72; i <= 0; ++i) {
            if (i % 3 != 0 && (i < -21 || i > -15)) continue;
            SampleBin bin;
            bin.x = i; bin.pre = i; bin.coherent = true;
            bin.post = i < -18 ? double (i) : -18. + (i + 18.) * 0.25;
            bin.delta = *bin.post - *bin.pre;
            if (i == -9) curve.focus = curve.bins.size();
            curve.bins.push_back (bin);
        }
        view.setSignalSnapshot (result); save ("06-static");
        auto& envelope = result.results.front();
        ++envelope.revision;
        envelope.metric = Metric::envelopeDb; envelope.unit = "dBFS"; envelope.focus = 58; envelope.bins.clear();
        for (int i = 0; i <= 500; ++i) {
            SampleBin bin; bin.x = i; bin.coherent = true;
            bin.pre = i >= 50 && i < 240 ? -6. : -30.;
            const double attack = 1. - std::exp (-std::max (0, std::min (i, 240) - 50) / 8.);
            const double release = std::exp (-std::max (0, i - 240) / 44.);
            bin.delta = -10. * attack * release;
            bin.post = *bin.pre + *bin.delta;
            envelope.bins.push_back (bin);
        }
        view.setSignalSnapshot (result); save ("07-envelope");
        auto& imd = result.results.front();
        ++imd.revision;
        imd.metric = Metric::imdDbc; imd.reference = "SMPTE"; imd.unit = "dBc"; imd.focus = 3; imd.bins.clear();
        // Discrete line spectrum. No synthetic interpolation between lines.
        for (int hz : { 60, 120, 6880, 6940, 7000, 7060, 7120, 14000 }) {
            SampleBin bin; bin.x = hz; bin.coherent = true;
            const bool carrier = hz == 60 || hz == 7000;
            bin.pre = carrier ? (hz == 60 ? 0. : -12.04) : -104.;
            bin.post = carrier ? *bin.pre : (std::abs (hz - 7000) == 60 ? -58. : -82.);
            bin.delta = *bin.post - *bin.pre;
            imd.bins.push_back (bin);
        }
        view.setSignalSnapshot (result); save ("08-imd", { "60", "120", "6.88k", "6.94k", "7k", "7.06k", "7.12k", "14k" });
        ++imd.revision; imd.band = "L"; imd.focus = 1; imd.bins = { imd.bins[2], imd.bins[3], imd.bins[5], imd.bins[6] };
        for (auto& bin : imd.bins) { bin.pre.reset(); bin.delta.reset(); }
        view.setSignalSnapshot (result); save ("08-post", { "6.88k", "6.94k", "7.06k", "7.12k" });
        auto noise = result; noise.selection.recipeCode = 30; noise.selection.family = "THD+N"; noise.viewingPlan = true;
        auto& harmonic = noise.results.front(); harmonic.metric = Metric::harmonicDbc;
        harmonic.reference = "POST / FUNDAMENTAL"; harmonic.band = "HARMONICS";
        noise.selection.sampleRate = 192000; harmonic.bins.clear(); harmonic.focus = 94;
        for (int k = 2; k <= 96; ++k)
            harmonic.bins.push_back ({ k * 1000., {}, -25. - k * .8, {}, {}, {}, true, {} });
        view.setSignalSnapshot (noise); save ("09-thdn", { "2k", "13k", "24k", "35k", "46k", "57k", "68k", "79k", "90k" });
        noise.results.clear(); view.setSignalSnapshot (noise); save ("09-passive-blank");
        auto grid = result; auto& thd = grid.results.front();
        thd.metric = Metric::harmonicDbc; thd.unit = "dB"; thd.reference = "THD"; thd.band = "LEVEL x FREQ";
        thd.bins.clear(); thd.focus = 1;
        for (double f : { 800., 1000., 1250. }) thd.bins.push_back ({ f, {}, -80. + f / 1000., {}, {}, {}, true, {} });
        view.setSignalSnapshot (grid); save ("09-thd");
        grid.selection.sampleRate = 32000; view.setSignalSnapshot (grid); save ("09-thd32");
        auto heat = result; heat.results.clear();
        for (int level = -3; level >= -60; level -= 3) {
            auto row = imd; row.unit = "dBc"; row.reference = "H2-H4"; row.metric = Metric::aliasDbc;
            row.row = level; row.focus = 88; row.bins.clear();
            for (int i = 0; i <= 96; ++i) {
                SampleBin bin; bin.x = 20. * std::pow (1000., i / 96.);
                bin.coherent = i != 63;
                if (bin.coherent)
                {
                    bin.pre = -114.; bin.post = -40. + level + (bin.x > 8000. ? 12. : 0.);
                }
                row.bins.push_back (bin);
            }
            heat.results.push_back (row);
        }
        view.setSignalSnapshot (heat); save ("09-alias");
        for (std::size_t j = 0; j < heat.results.size(); ++j)
        {
            auto& r = heat.results[j]; r.reference = "FOLD"; r.row = 13000. + 400. * double (j); r.band = "L";
            r.focus = 0; r.bins = { { 48000. - 2. * *r.row, {}, -62. + double (j), {}, {}, {}, true, {} } };
        }
        view.setSignalSnapshot (heat); save ("09-fold");
        auto matrix = result; matrix.results.clear();
        for (auto path : { "L-R GAIN", "L-R PHASE", "R>L XT", "L>R XT", "L>L", "L>R", "R>R", "R>L" })
        {
            auto entry = series; entry.metric = Metric::stereo; entry.unit = juce::String (path).endsWith (" PHASE") ? "rad" : "dB"; entry.reference = path; entry.band = "L/R";
            for (auto& v : entry.bins)
            {
                if (! v.coherent) continue;
                v.pre.reset(); v.delta.reset(); v.low.reset(); v.high.reset();
                v.post = (path[0] == path[2] || path[1] == '-' ? 0. : -42.) + (path[0] == 'R' ? -1. : 1.) * std::sin (std::log (v.x)) * 0.8;
            }
            matrix.results.push_back (entry);
        }
        view.setSignalSnapshot (matrix); save ("10-stereo");
        if (pages && pages->isVisible() && pages->isEnabled()) { pages->onClick(); save ("10-detail"); }
        auto loud = result; loud.results.clear();
        const char* refs[] = { "INTEGRATED", "TRUE PEAK", "SAMPLE PEAK", "INTERSAMPLE" };
        const char* units[] = { "LUFS", "dBTP", "dBFS", "dB" };
        for (int z = 0; z < 4; ++z)
        {
            auto lane = series; lane.metric = Metric::loudness; lane.unit = units[z];
            lane.reference = refs[z]; lane.focus = 1; lane.bins.clear();
            for (int take = 0; take < 3; ++take) {
                SampleBin bin; bin.x = 5000. * take; bin.coherent = true;
                if (z < 3)
                {
                    bin.pre = (z == 0 ? -20. : z == 1 ? -6. : -6.5) + take * .1;
                    bin.delta = z == 0 ? 2. : z == 1 ? 3. : 2.5;
                    bin.post = *bin.pre + *bin.delta;
                }
                else bin.post = 1.;
                lane.bins.push_back (bin);
            }
            loud.results.push_back (lane);
        }
        auto peaks = loud; peaks.results.erase (peaks.results.begin()); peaks.selection.recipeCode = 14;
        loud.results.resize (2); loud.selection.recipeCode = 16;
        view.setSignalSnapshot (loud); save ("11-loudness");
        view.setSignalSnapshot (peaks); save ("11-peaks");
        auto hardware = result; hardware.selection.recipeCode = 10; hardware.selection.family = "SYNC"; hardware.viewingPlan = true;
        auto& hw = hardware.results.front(); hw.bins.clear(); hw.focus = 1;
        hw.metric = Metric::loopback; hw.reference = "UNCALIBRATED"; hw.unit = "samples"; hw.band = "SYNC";
        for (int n = 1; n <= 3; ++n)
            hw.bins.push_back ({ double (n), {}, 368. + n * .06, {}, {}, {}, true, {} });
        view.setSignalSnapshot (hardware); save ("12-hardware");
        auto decay = result; decay.results.clear();
        for (int i = 16; i <= 32; ++i)
        {
            auto sample = series; sample.unit = "dB"; sample.metric = Metric::decay;
            sample.reference = "OBSERVED"; sample.band = "1/3 OCT"; sample.row = 48. * std::pow (10000. / 48., i / 32.); sample.focus = 4; sample.bins.clear();
            for (int k = 0; k < 16; ++k)
            {
                const double loss = -k * (3. + 1.8 * std::sin (i * .68) + i * .057);
                sample.bins.push_back ({ k * 512000. / decay.selection.sampleRate, {}, loss, {}, {}, {}, true, {} });
            }
            decay.results.push_back (sample);
        }
        auto wide = decay.results.front(); wide.row.reset(); wide.band = "FULL"; decay.results.insert (decay.results.begin(), wide);
        view.setSignalSnapshot (decay); save ("13-wide");
        if (pages && pages->isVisible() && pages->isEnabled()) pages->onClick();
        save ("13-decay");
        auto cpu = result; cpu.results.clear(); cpu.selection.recipeCode = 44; cpu.selection.family = "CPU"; cpu.selection.buffer = 256; cpu.viewingPlan = true;
        cpu.selection.repeats = 3; cpu.selection.focus = 0; cpu.selection.segments.resize (1); cpu.selection.segments[0].wave = Wave::pink;
        for (auto key : { "P50", "P99" }) {
            auto lane = series; lane.metric = Metric::load; lane.reference = key; lane.unit = "ms"; lane.band = "CHAIN"; lane.focus = 1; lane.bins.clear(); lane.blocks = 200;
            for (int n : { 128, 256, 512 }) {
                const auto ms = (.225 + n * .00164) * (lane.reference == "P50" ? 1. : 2.47);
                lane.bins.push_back ({ double (n), {}, ms, {}, {}, {}, true, {} });
            }
            cpu.results.push_back (lane);
        }
        view.setSignalSnapshot (cpu); save ("14-cpu");
        for (auto& lane : cpu.results) { lane.bins = { lane.bins[1] }; lane.focus = 0; }
        view.setSignalSnapshot (cpu); save ("14-block");
    }
}
