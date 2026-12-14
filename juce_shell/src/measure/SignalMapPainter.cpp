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
