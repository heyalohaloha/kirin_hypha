// Included in measure_face::plot by SignalResultPainter.cpp.
// Every rectangle represents one observed bin. Missing cells remain blank.
bool measuredMap (juce::Graphics& g, const presentation::Context& c,
                  const SignalSnapshot& snap, const MeasureLayout& layout)
{
    const auto& first = snap.results.front();
    const bool fold = first.reference == "FOLD";
    const bool sweep = first.metric == Metric::harmonicDbc && first.band == "SWEEP";
    const auto coordinate = [sweep] (const ResultSeries& r) -> std::optional<double> {
        if (sweep && r.supportsPlot() && ! r.row) return r.reference.substring (1).getIntValue();
        return sweep ? std::optional<double> {} : r.row;
    };
    auto head = layout.header;
    label (g, c, fold ? "FOLDED OUTPUT" : "HARMONICS / ALIAS", head.removeFromLeft (225), gold, 16);
    label (g, c, first.reference + "   " + first.band, head, muted, 13);
    auto area = layout.main;
    surface (g, area);
    const auto field = area.reduced (53, 27);
    if (field.getWidth() < 160 || field.getHeight() < 90) return true;

    double left = 1.e10, right = -1.e10, bottom = 1.e10, top = -1.e10;
    std::vector<double> xs, ys;
    const auto& series = snap.results;
    const auto invalid = [&] {
        label (g, c, juce::String::fromUTF8 (u8"—"), field, muted, 18, juce::Justification::centred);
        return true;
    };
    for (const auto& row : series)
    {
        const auto axisRow = coordinate (row);
        if (! row.matches (snap.selection) || row.metric != first.metric || row.unit != first.unit
            || row.trial != first.trial || row.band != first.band || (! sweep && row.reference != first.reference) || row.revision != first.revision
            || ! validValue (axisRow)) return invalid();
        if (! sweep && (fold ? (*axisRow <= 0. || *axisRow >= snap.selection.sampleRate / 2.)
                 : (*axisRow < -240. || *axisRow > 0.))) return invalid();
        ys.push_back (*axisRow);
        bottom = std::min (bottom, *axisRow);
        top = std::max (top, *axisRow);
        double last = -1.;
        for (const auto& bin : row.bins)
        {
            if (! std::isfinite (bin.x) || bin.x <= last || bin.x <= 0.)
                return invalid();
            last = bin.x;
            if (bin.x >= snap.selection.sampleRate / 2.)
            {
                if (sweep && ! bin.coherent && bin.missingReason.isNotEmpty() && ! bin.pre && ! bin.post && ! bin.delta) continue;
                return invalid();
            }
            const double axis = fold ? bin.x : std::log10 (bin.x);
            xs.push_back (axis);
            left = std::min (left, axis); right = std::max (right, axis);
        }
    }
    if (xs.empty()) return invalid();
    std::sort (ys.begin(), ys.end());
    if (std::adjacent_find (ys.begin(), ys.end()) != ys.end()) return invalid();
    std::sort (xs.begin(), xs.end());
    const auto spacing = [] (const auto& coordinates) {
        double step = 1.e12;
        for (std::size_t i = 1; i < coordinates.size(); ++i)
            if (coordinates[i] > coordinates[i - 1])
                step = std::min (step, coordinates[i] - coordinates[i - 1]);
        return step < 1.e12 ? step : 1.;
    };
    const double dx = spacing (xs), dy = spacing (ys);
    const float w = float (field.getWidth() * dx / (right - left + dx));
    const float h = float (field.getHeight() * dy / (top - bottom + dy));
    for (const auto& row : series)
    {
        const auto axisRow = coordinate (row);
        const float y = float (field.getY()) + float ((top - *axisRow) / dy) * h;
        for (const auto& v : row.bins)
        {
            if (! v.coherent || ! v.missingReason.isEmpty() || ! validValue (v.post)) continue;
            const float x = float (field.getX()) + float (((fold ? v.x : std::log10 (v.x)) - left) / dx) * w;
            const auto k = juce::jlimit (0.f, 1.f, float ((*v.post + 120.) / 120.));
            const auto cold = juce::Colour (0xff3b4b50);
            g.setColour (k < .5f ? cold.interpolatedWith (cyan, k * 2.f)
                                 : cyan.interpolatedWith (gold, k * 2.f - 1.f));
            // An 8192-bin fold can be less than one pixel wide. Mark only the measured centre.
            if (fold) g.fillEllipse (x + .5f * w - 2.f, y + .5f * h - 2.f, 4.f, 4.f);
            else g.fillRect (x, y, w * .98f, h * .98f);
        }
    }
    // Round the interval before placing marks, never a value at a fractional tick.
    const auto nice = [] (double span) { return std::max (1., std::round (tickExtent (span * .6) / 3.)); };
    int lastRight = area.getX();
    const auto tickX = [&] (double hz) {
        const auto axis = fold ? hz : std::log10 (hz);
        if (left != right && (axis < left || axis > right)) return;
        const auto t = left == right ? .5 : (axis - left) / (right - left);
        const auto x = int (field.getX() + .5 * w + t * (field.getWidth() - w));
        if (x - 38 < lastRight) return;
        label (g, c, number (hz, 0) + " Hz",
               { x - 38, field.getBottom() + 3, 76, 22 }, muted, 13, juce::Justification::centred);
        lastRight = x + 38;
    };
    if (left == right) tickX (fold ? left : std::pow (10., left));
    else if (fold)
    {
        const double step = nice (right - left);
        for (auto hz = std::ceil (left / step) * step; hz <= right; hz += step) tickX (hz);
        if (lastRight == area.getX()) tickX (left);
    }
    else
    {
        for (double hz : { 20., 50., 100., 200., 500., 1000., 2000., 5000., 10000., 20000., 50000., 100000. })
            tickX (hz);
        if (lastRight == area.getX()) tickX (std::pow (10., left));
    }
    const auto step = sweep ? 1. : nice (top - bottom);
    const double high = bottom == top || std::floor (top / step) * step < bottom ? top : std::floor (top / step) * step;
    for (double tick = high; tick >= bottom; tick -= step)
    {
        const double t = top == bottom ? .5 : (top - tick) / (top - bottom);
        const auto y = int (field.getY() + .5 * h + t * (field.getHeight() - h));
        label (g, c, sweep ? "H" + number (tick, 0) : number (tick, 0),
               { area.getX(), y - 9, 48, 18 }, muted, 13, juce::Justification::centredRight);
    }
    label (g, c, sweep ? "ORDER" : fold ? "INPUT Hz    /    OUTPUT Hz" : "dBFS", area.removeFromTop (22), muted, 12);
    const auto& p = first.bins[first.focus];
    const auto value = [&] (const auto& v) {
        return p.coherent && p.missingReason.isEmpty() && validValue (v)
             ? number (*v, 2) + " " + first.unit : juce::String::fromUTF8 (u8"—");
    };
    card (g, c, layout.row (0, 4), sweep ? "ORDER" : "INPUT", sweep ? first.reference : number (*first.row, 1) + (fold ? " Hz" : " dBFS"));
    card (g, c, layout.row (1, 4), fold ? "OUTPUT" : "FREQ", number (p.x, 1) + " Hz");
    const auto trend = [&] (auto member) {
        std::vector<float> result;
        result.reserve (first.bins.size());
        for (const auto& item : first.bins)
            result.push_back (item.coherent && item.missingReason.isEmpty() && validValue (item.*member)
                              ? float (*(item.*member)) : std::numeric_limits<float>::quiet_NaN());
        return result;
    };
    card (g, c, layout.row (2, 4), "PRE", value (p.pre), trend (&SampleBin::pre));
    card (g, c, layout.row (3, 4), "POST", value (p.post), trend (&SampleBin::post));
    auto key = layout.controls;
    label (g, c, "POST", key.removeFromLeft (90), muted, 14);
    label (g, c, "-120", key.removeFromLeft (90), muted, 14);
    label (g, c, "-60", key.removeFromLeft (90), cyan, 14);
    label (g, c, "0  " + first.unit, key, gold, 14);
    return true;
}

// ProductStereoSeries::expose also emits gain difference, phase, and XT.
// Separate the four transfer paths from differences and crosstalk.
bool measuredMatrix (juce::Graphics& g, const presentation::Context& c,
                     const SignalSnapshot& snap, const MeasureLayout& layout)
{
    const auto& first = snap.results.front();
    const bool ms = first.band == "M/S";
    const bool detail = snap.hasPages() && snap.response.page == 1;
    const auto path = [ms, detail] (int i) -> juce::String {
        const char* lrDiff[] = { "L-R GAIN", "R>L XT", "L>R XT", "L-R PHASE" };
        const char* msDiff[] = { "M-S GAIN", "S>M XT", "M>S XT", "M-S PHASE" };
        if (detail) return ms ? msDiff[i] : lrDiff[i];
        const char* lr[] = { "L>L", "R>L", "L>R", "R>R" };
        const char* midSide[] = { "M>M", "S>M", "M>S", "S>S" };
        return ms ? midSide[i] : lr[i];
    };
    auto head = layout.header;
    label (g, c, detail ? "DIFFERENCE / CROSSTALK" : "TRANSFER MATRIX    dB / Hz", head.removeFromLeft (320), gold, 16);
    label (g, c, first.band, head, muted, 14);
    const auto invalid = [&] {
        label (g, c, juce::String::fromUTF8 (u8"—"), layout.main, muted, 18, juce::Justification::centred);
        return true;
    };
    if (! ms && first.band != "L/R") return invalid();
    const ResultSeries* lanes[4] {};
    double lo = -60., hi = 0.;
    for (const auto& r : snap.results)
    {
        if (! r.matches (snap.selection) || r.trial != first.trial || r.revision != first.revision
            || r.band != first.band || r.metric != Metric::stereo) return invalid();
        for (int i = 0; i < 4; ++i)
        {
            if (r.reference != path (i)) continue;
            if (r.unit != (detail && i == 3 ? "rad" : "dB") || lanes[i]) return invalid();
            lanes[i] = &r;
            if (detail && (i == 0 || i == 3)) continue;
            for (const auto& p : r.bins)
                if (inRange (p) && validValue (p.post))
                {
                    lo = std::min (lo, 20. * std::floor (*p.post / 20.));
                    hi = std::max (hi, 5. * std::ceil (*p.post / 5.));
                }
        }
    }
    lo = hi - 15. * std::ceil ((hi - lo) / 15.);
    const auto dash = juce::String::fromUTF8 (u8"—");
    for (int i = 0; i < 4; ++i)
    {
        const int w = layout.main.getWidth() / 2, h = layout.main.getHeight() / 2;
        const auto pane = Box (layout.main.getX() + i % 2 * w, layout.main.getY() + i / 2 * h, w, h).reduced (1);
        surface (g, pane);
        FrequencyScale scale { pane.withTrimmedLeft (40).withTrimmedRight (22).reduced (0, 24) };
        const auto box = scale.axes;
        if (box.getWidth() < 90 || box.getHeight() < 40) continue;
        const auto ink = i == 0 || i == 3 ? gold : cyan;
        const bool angle = detail && i == 3;
        const auto unit = angle ? juce::String::fromUTF8 (u8"°") : juce::String (" dB");
        const auto factor = angle ? 180. / juce::MathConstants<double>::pi : 1.;
        const auto key = path (i).replace (">", juce::String::fromUTF8 (u8"→"));
        double high = hi, low = lo;
        if (detail && (i == 0 || angle))
        {
            double peak = 0.;
            if (lanes[i])
                for (const auto& p : lanes[i]->bins)
                    if (inRange (p) && validValue (p.post)) peak = std::max (peak, factor * std::abs (*p.post));
            high = angle ? 180. : tickExtent (std::max (.1, peak)); low = -high;
        }
        label (g, c, detail ? key + unit : key, pane.withHeight (22), ink, 14, juce::Justification::centred);
        for (int j = 0; j < 4; ++j)
        {
            const auto y = box.getY() + j * box.getHeight() / 3;
            line (g, { float (box.getX()), float (y) }, { float (box.getRight()), float (y) }, grid);
            label (g, c, number (high - j * (high - low) / 3., high < 3. && low == -high ? 2 : 0), { pane.getX(), y - 9, 36, 18 }, muted, 12);
        }
        label (g, c, "20", { box.getX(), box.getBottom(), 42, 20 }, muted, 12);
        label (g, c, "20k", { box.getRight() - 30, box.getBottom(), 40, 20 }, muted, 12);
        std::vector<float> trend;
        std::optional<Dot> prev;
        double prior = 0.;
        if (! lanes[i]) { card (g, c, layout.row (i, 4), key, dash); continue; }
        for (const auto& p : lanes[i]->bins)
        {
            if (! inRange (p) || ! validValue (p.post))
            {
                prev.reset(); trend.push_back (std::numeric_limits<float>::quiet_NaN()); continue;
            }
            const double value = *p.post * factor;
            if (angle && prev && std::abs (value - prior) > 180.)
            {
                prev.reset(); trend.push_back (std::numeric_limits<float>::quiet_NaN());
            }
            prior = value;
            trend.push_back (float (value));
            const Dot here { scale.x (p.x), float (box.getY()) + float ((high - value) / (high - low)) * float (box.getHeight()) };
            if (prev && prev->x < here.x)
            {
                line (g, *prev, here, ink.withAlpha (.12f), 4.f);
                line (g, *prev, here, ink, 2.f);
            }
            else { g.setColour (ink); g.fillEllipse (here.x - 1, here.y - 1, 2.f, 2.f); }
            prev = here;
        }
        const auto& p = lanes[i]->bins[lanes[i]->focus];
        card (g, c, layout.row (i, 4), key + (inRange (p) ? "  " + number (p.x, 0) + " Hz" : ""),
              inRange (p) && validValue (p.post) ? number (*p.post * factor, 2) + unit : dash, trend);
    }
    auto key = layout.controls;
    label (g, c, detail ? "DIFFERENCE" : "DIRECT", key.removeFromLeft (118), gold, 14);
    label (g, c, detail ? "XT   /   Hz" : "CROSS", key.removeFromLeft (118), cyan, 14);
    return true;
}

bool measuredLoudness (juce::Graphics& g, const presentation::Context& c,
                    const SignalSnapshot& snap, const MeasureLayout& layout)
{
    const auto& s = snap.results.front();
    auto head = layout.header;
    label (g, c, "LOUDNESS / TRUE PEAK", head.removeFromLeft (258), gold, 16);
    label (g, c, s.band + "   ms", head, muted, 14);
    const char* order[] = { "INTEGRATED", "TRUE PEAK", "SAMPLE PEAK", "INTERSAMPLE" };
    auto graph = layout.main;
    for (int i = 0; i < 4; ++i)
    {
        auto pane = graph.removeFromTop (layout.main.getHeight() / 4).reduced (0, 1);
        surface (g, pane);
        const ResultSeries* found = nullptr;
        for (const auto& entry : snap.results)
        {
            if (entry.reference != order[i]) continue;
            if (found || entry.metric != s.metric || entry.trial != s.trial || entry.revision != s.revision || entry.band != s.band
                || ! entry.supportsPlot() || ! entry.matches (snap.selection)) { found = nullptr; break; }
            found = &entry;
        }
        label (g, c, order[i], pane.removeFromLeft (124), muted, 13);
        if (! found)
        {
            label (g, c, juce::String::fromUTF8 (u8"—"), pane, muted, 14, juce::Justification::centred);
            card (g, c, layout.row (i, 4), order[i], juce::String::fromUTF8 (u8"—"));
            continue;
        }
        const auto& focus = found->bins[found->focus];
        const auto reading = [&] (const auto& v)
        { return inRange (focus, true) && focus.x >= 0. && validValue (v) ? number (*v, 2) : juce::String::fromUTF8 (u8"—"); };
        std::vector<float> trend;
        for (const auto& sample : found->bins)
            trend.push_back (inRange (sample, true) && sample.x >= 0. && validValue (sample.post)
                             ? float (*sample.post) : std::numeric_limits<float>::quiet_NaN());
        card (g, c, layout.row (i, 4), found->unit + "   POST", reading (focus.post), trend);
        auto column = pane.removeFromRight (84);
        if (i != 3)
        {
            label (g, c, reading (focus.pre), column.removeFromTop (column.getHeight()/3), pre, 14);
            label (g, c, reading (focus.delta) + (i == 0 ? " LU" : " dB"), column.removeFromBottom (column.getHeight()/2), cyan, 13);
        }
        label (g, c, reading (focus.post), column, gold, 15);
        double firstMs = 1.e10, endMs = -1.e10;
        for (const auto& v : found->bins)
            if (std::isfinite (v.x) && v.x >= 0. && v.x <= 1.e8)
            { firstMs = std::min (firstMs, v.x); endMs = std::max (endMs, v.x); }
        if (endMs < firstMs) continue;
        auto plotArea = pane.reduced (22, 12);
        if (plotArea.getWidth() < 55 || plotArea.getHeight() < 18) continue;
        double floor = i == 3 ? 0. : -36., ceiling = i == 3 ? 3. : 6.;
        for (const auto& b : found->bins)
            if (inRange (b, true) && b.x >= 0.)
                for (const auto& v : { b.pre, b.post })
                    if (validValue (v))
                    {
                        floor = std::min (floor, std::floor (*v / 6.) * 6.);
                        ceiling = std::max (ceiling, std::ceil (*v / 6.) * 6.);
                    }
        const auto y = [&] (double v) {
            return float (plotArea.getBottom()) - float ((v - floor) / (ceiling - floor)) * float (plotArea.getHeight());
        };
        for (const auto level : { floor, 0., ceiling })
            line (g, { float (plotArea.getX()), y (level) }, { float (plotArea.getRight()), y (level) }, grid);
        for (const auto level : { floor, ceiling })
            label (g, c, number (level, 0), { plotArea.getX() - 44, int (y (level)) - 8, 36, 16 },
                   muted, 11, juce::Justification::centredRight);
        for (const auto& bin : found->bins)
        {
            if (! inRange (bin, true) || bin.x < 0.) continue;
            const auto ratio = firstMs == endMs ? 0.5 : (bin.x - firstMs) / (endMs - firstMs);
            const float x = float (plotArea.getX()) + float (ratio) * float (plotArea.getWidth());
            const double gap = std::min (ratio, 1. - ratio) * plotArea.getWidth();
            if (bin.x == firstMs || bin.x == endMs || gap > 64.)
                label (g, c, number (bin.x, 0), { int (x) - 32, plotArea.getBottom() + 1, 64, 11 }, muted, 10, juce::Justification::centred);
            const auto bar = [&] (const auto& v, float offset, juce::Colour colour) {
                if (! validValue (v) || *v < floor || *v > ceiling) return;
                line (g, { x + offset, y (floor) }, { x + offset, y (*v) }, colour, 4.f);
                g.setColour (colour);
                g.fillEllipse (x + offset - 2.f, y (*v) - 2.f, 4.f, 4.f);
            };
            if (i != 3) bar (bin.pre, -3.f, pre);
            bar (bin.post, 3.f, gold);
        }
    }
    auto key = layout.controls;
    label (g, c, "PRE", key.removeFromLeft (74), pre, 14);
    label (g, c, "POST", key.removeFromLeft (74), gold, 14);
    label (g, c, juce::String::fromUTF8 (u8"Δ  POST − PRE       INTERSAMPLE  ·  POST TP − POST SP"), key, cyan, 13);
    return true;
}

bool measuredLoopback (juce::Graphics& g, const presentation::Context& c,
                       const SignalSnapshot& snap, const MeasureLayout& layout)
{
    const auto& s = snap.results.front();
    auto head = layout.header;
    label (g, c, "HARDWARE    DELAY / ms", head.removeFromLeft (254), gold, 16);
    const bool raw = s.reference == "UNCALIBRATED" && s.band == "SYNC" && ! s.loopCalibration;
    const bool calibrated = s.reference == "LOOPBACK" && snap.selection.calibration
                          && s.loopCalibration == snap.selection.calibration;
    label (g, c, calibrated ? s.reference : "SYNC  /  UNCALIBRATED", head, muted, 14);
    surface (g, layout.main);
    const auto noData = [&] {
        label (g, c, juce::String::fromUTF8 (u8"—"), layout.main, muted, 17, juce::Justification::centred);
        return true;
    };
    if ((! raw && ! calibrated) || snap.results.size() != 1 || s.bins.size() != 3) return noData();
    double lo = 1.e12, hi = -1.e12;
    const double toMs = 1000. / snap.selection.sampleRate;
    std::vector<float> trend;
    for (const auto& bin : s.bins)
    {
        if (! inRange (bin, true) || ! validValue (bin.post) || *bin.post < 0.
            || bin.x != double (trend.size() + 1)) return noData();
        if (calibrated && (! validValue (bin.pre) || ! validValue (bin.delta))) return noData();
        lo = std::min (lo, *bin.post);
        hi = std::max (hi, *bin.post);
        trend.push_back (float (*bin.post * toMs));
    }
    const bool unstable = hi - lo >= 1.;
    if (unstable)
        label (g, c, "DELAY UNSTABLE", head, gold, 14, juce::Justification::centredRight);
    const auto area = layout.main.reduced (48, 28);
    const auto ceiling = tickExtent (std::max (0.025, hi * toMs));
    for (int i = 0; i <= 3; ++i)
    {
        const int y = area.getBottom() - i * area.getHeight() / 3;
        line (g, { float (area.getX()), float (y) }, { float (area.getRight()), float (y) }, grid);
        label (g, c, number (ceiling * i / 3., ceiling >= 300. ? 0 : ceiling >= 30. ? 1 : 2), { area.getX() - 46, y - 9, 44, 18 }, muted, 12);
    }
    for (int i = 0; i < 3; ++i)
    {
        const auto& v = s.bins[std::size_t (i)];
        const int x = area.getX() + (i * 2 + 1) * area.getWidth() / 6;
        const auto y = float (area.getBottom()) - float (*v.post * toMs / ceiling) * float (area.getHeight());
        line (g, { float (x), float (area.getBottom()) }, { float (x), y }, gold, 2.f);
        g.setColour (cyan);
        g.fillEllipse (float (x) - 3, y - 3, 6.f, 6.f);
        label (g, c, number (*v.post * toMs, 3), { x - 40, int (y) - 22, 80, 18 }, gold, 13, juce::Justification::centred);
        label (g, c, juce::String (i + 1), { x - 20, area.getBottom(), 40, 20 }, muted, 12, juce::Justification::centred);
    }
    const auto& focus = s.bins[s.focus];
    card (g, c, layout.row (0, 3), "RETURN", number (*focus.post * toMs, 3) + " ms", trend);
    card (g, c, layout.row (1, 3), "SPREAD", number (hi - lo, 2) + " smp");
    card (g, c, layout.row (2, 3), "I/F CORRECTED", calibrated && ! unstable ? number (*focus.delta * toMs, 3) + " ms"
                                                            : juce::String::fromUTF8 (u8"—"));
    label (g, c, "SYNC   /   3 RETURNS     " + number (snap.selection.sampleRate, 0) + " Hz",
           layout.controls, muted, 14);
    return true;
}

// A single unbanded series is a full-range measurement, never an invented frequency map.
bool measuredDecay (juce::Graphics& g, const presentation::Context& c,
                    const SignalSnapshot& snap, const MeasureLayout& layout)
{
    const auto first = snap.resultIndex();
    const auto& a = snap.results[first];
    const bool bands = a.row.has_value();
    const auto end = bands ? snap.results.size() : first + 1;
    const auto& b = snap.results[end - 1];
    auto head = layout.header;
    label (g, c, "DECAY   /   dB", head.removeFromLeft (160), gold, 16);
    label (g, c, bands ? "BAND ENERGY" : "FULL BAND", head, muted, 14);
    surface (g, layout.main);
    const auto box = layout.main.reduced (49, 25);
    const auto missing = juce::String::fromUTF8 (u8"—");
    const auto invalid = [&] { label (g, c, missing, box, muted, 17, juce::Justification::centred); return true; };
    if (end != snap.results.size() && ! snap.hasPages()) return invalid();
    const auto available = [] (const SampleBin& v) { return inRange (v, true) && validValue (v.post); };
    double hz = 0., largest = 60.;
    for (auto i = first; i < end; ++i)
    {
        const auto& r = snap.results[i];
        if (! r.matches (snap.selection) || r.trial != a.trial || r.revision != a.revision || r.metric != a.metric
            || r.unit != a.unit || r.band != a.band || r.reference != a.reference || r.bins.size() != a.bins.size()
            || (bands && (! validValue (r.row) || *r.row <= hz || *r.row > snap.selection.sampleRate / 2.))) return invalid();
        if (bands) hz = *r.row;
        double last = -1.;
        for (std::size_t k = 0; k < r.bins.size(); ++k)
        {
            const auto& v = r.bins[k];
            if (v.x != a.bins[k].x || v.x <= last || v.x < 0. || v.x > 1.e8) return invalid();
            if (available (v)) largest = std::max (largest, std::abs (*v.post));
            last = v.x;
        }
    }
    const double span = a.bins.back().x;
    const double duration = tickExtent (span);
    const double floor = std::ceil (largest / 30.) * 30.;
    const auto y = [&] (double t) { return float (box.getY()) + float (t * box.getHeight() / duration); };
    const auto x = [&] (double t) { return float (box.getX()) + float (t * box.getWidth()); };
    for (int i = 0; i <= 3; ++i)
    {
        const double t = i / 3.;
        const float yy = y (duration * t);
        line (g, { x (0.), yy }, { x (1.), yy }, grid);
        const double mark = bands ? duration * t : -floor * t;
        label (g, c, number (mark, bands && duration < 3. ? 2 : 0), { box.getX() - 47, int (yy) - 9, 45, 18 }, muted, 12);
        if (! bands) label (g, c, number (duration * t, duration < 3. ? 2 : 0) + (i == 3 ? " ms" : ""),
                           { int (x (t)) - 40, box.getBottom(), 80, 22 }, muted, 12, juce::Justification::centred);
    }
    const double logSpan = ! bands || a.row == b.row ? 1. : std::log (*b.row / *a.row);
    const float width = float (std::min (36., 0.90 * box.getWidth() * std::log (10000. / 48.) / (32. * logSpan)));
    const float height = float (std::min (18., 0.88 * box.getHeight() * 512000. / (snap.selection.sampleRate * duration)));
    for (auto i = first; i < end; ++i)
    {
        const auto& r = snap.results[i];
        const double column = ! bands || a.row == b.row ? .5 : std::log (*r.row / *a.row) / logSpan;
        if (bands && ((i - first) % 4 == 0 || (i + 1 == end && (i - first) % 4 >= 3)))
            label (g, c, number (*r.row, 0), { int (x (column)) - 32, box.getBottom() + 3, 64, 22 }, muted, 12, juce::Justification::centred);
        bool prior = false; juce::Point<float> previous;
        for (const auto& v : r.bins)
        {
            if (! available (v) || *v.post > 0.) { prior = false; continue; }
            const auto ink = cyan.interpolatedWith (gold, float (1. + *v.post / floor));
            const juce::Point<float> point (x (bands ? column : v.x / duration), y (bands ? v.x : duration * -*v.post / floor));
            if (prior && ! bands) line (g, previous, point, gold, 2.f);
            g.setColour (ink);
            if (bands) g.fillRoundedRectangle (point.x - width / 2, point.y - height / 2, width, height, 1.f);
            else g.fillEllipse (point.x - 2.f, point.y - 2.f, 4.f, 4.f);
            previous = point; prior = true;
        }
    }
    const auto values = [&] (const ResultSeries& r) {
        std::vector<float> trend;
        for (const auto& v : r.bins)
            trend.push_back (available (v) && *v.post <= 0. ? float (*v.post) : std::numeric_limits<float>::quiet_NaN());
        return trend;
    };
    const auto value = [&] (const SampleBin& v) { return available (v) && *v.post <= 0. ? number (*v.post, 1) + " dB" : missing; };
    card (g, c, layout.row (0, 3), "SPAN", number ((span - a.bins.front().x) / 1000., 3) + " s");
    card (g, c, layout.row (1, 3), bands ? "LOW END" : "CURSOR", value (bands ? a.bins.back() : a.bins[a.focus]), values (a));
    card (g, c, layout.row (2, 3), bands ? "HIGH END" : "END", value (b.bins.back()), values (b));
    auto key = layout.controls;
    label (g, c, bands ? "TIME ms   /   FREQ Hz" : "ENERGY dB   /   TIME ms", key.removeFromLeft (235), muted, 13);
    label (g, c, number (-floor, 0) + " dB", key.removeFromLeft (86), cyan, 14);
    label (g, c, "0 dB", key, gold, 14);
    return true;
}
