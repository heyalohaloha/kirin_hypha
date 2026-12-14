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
