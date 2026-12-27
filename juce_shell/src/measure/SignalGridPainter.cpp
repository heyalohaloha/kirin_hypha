// Included in measure_face::plot by SignalResultPainter.cpp.
// Every rectangle represents one observed bin. Missing cells remain blank.
// The map's own words. "FREQ" alone is the feature's name in the catalog, so it is not looked up.
juce::String mapWord (const char* english, const char* japanese)
{
    return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (japanese)
                                                       : juce::String (english);
}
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
    label (g, c, fold ? mapWord ("FOLDED OUTPUT", u8"折り返した出力") : mapWord ("HARMONICS / ALIAS", u8"倍音 ／ 折り返し"),
           head.removeFromLeft (225), gold, 16);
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
    xs.erase (std::unique (xs.begin(), xs.end()), xs.end());
    // Neighbouring cells share one edge, on a whole pixel, so no grid shows. A
    // wider interval is an unmeasured region: it keeps its own width and stays blank.
    const auto extent = [] (const std::vector<double>& v, double at, double step) {
        const auto it = std::lower_bound (v.begin(), v.end(), at);
        const auto joined = [step] (double gap) { return gap <= step * 1.5 ? gap / 2. : step / 2.; };
        return std::pair { at - (it != v.begin() ? joined (at - *std::prev (it)) : step / 2.),
                           at + (std::next (it) != v.end() ? joined (*std::next (it) - at) : step / 2.) };
    };
    const float w = float (field.getWidth() * dx / (right - left + dx));
    const float h = float (field.getHeight() * dy / (top - bottom + dy));
    const auto px = [&] (double u) {
        return juce::roundToInt (field.getX() + (u - (left - dx / 2.)) / (right - left + dx) * field.getWidth());
    };
    const auto py = [&] (double v) {
        return juce::roundToInt (field.getY() + ((top + dy / 2.) - v) / (top - bottom + dy) * field.getHeight());
    };
    for (const auto& row : series)
    {
        const auto axisRow = coordinate (row);
        const auto [low, high] = extent (ys, *axisRow, dy);
        for (const auto& v : row.bins)
        {
            if (! v.coherent || ! v.missingReason.isEmpty() || ! validValue (v.post)) continue;
            const double axis = fold ? v.x : std::log10 (v.x);
            const auto k = juce::jlimit (0.f, 1.f, float ((*v.post + 120.) / 120.));
            const auto cold = juce::Colour (0xff3b4b50);
            g.setColour (k < .5f ? cold.interpolatedWith (cyan, k * 2.f)
                                 : cyan.interpolatedWith (gold, k * 2.f - 1.f));
            // An 8192-bin fold can be less than one pixel wide. Mark only the measured centre.
            if (fold)
                g.fillEllipse (float (field.getX()) + float ((axis - left) / dx) * w + .5f * w - 2.f,
                               float (field.getY()) + float ((top - *axisRow) / dy) * h + .5f * h - 2.f, 4.f, 4.f);
            else
            {
                const auto [from, to] = extent (xs, axis, dx);
                g.fillRect (Box::leftTopRightBottom (px (from), py (high), px (to), py (low)));
            }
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
        const int half = fold ? 38 : 24; // the same short names as the response figure
        if (x - half < lastRight) return;
        const auto name = fold ? number (hz, 0) + " Hz"
                        : hz < 1000. ? number (hz, 0) : number (hz / 1000., 0) + "k";
        faceLabel (g, c, name, { x - half, field.getBottom() + 3, half * 2, 22 }, muted, 13, juce::Justification::centred);
        lastRight = x + half;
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
        faceLabel (g, c, sweep ? "H" + number (tick, 0) : number (tick, 0),
                   { area.getX(), y - 10, 49, 20 }, muted, 13, juce::Justification::centredRight);
    }
    label (g, c, sweep ? mapWord ("ORDER", u8"次数")
                 : fold ? mapWord ("INPUT Hz    /    OUTPUT Hz", u8"入力 Hz    /    出力 Hz") : juce::String ("dBFS"),
           area.removeFromTop (22), muted, 13);
    const auto& p = first.bins[first.focus];
    const auto value = [&] (const auto& v) {
        return p.coherent && p.missingReason.isEmpty() && validValue (v)
             ? number (*v, 2) + " " + first.unit : juce::String::fromUTF8 (u8"—");
    };
    card (g, c, layout.row (0, 4), sweep ? mapWord ("ORDER", u8"次数") : mapWord ("INPUT", u8"入力"),
          sweep ? first.reference : number (*first.row, 1) + (fold ? " Hz" : " dBFS"));
    card (g, c, layout.row (1, 4), fold ? mapWord ("OUTPUT", u8"出力") : mapWord ("FREQ", u8"周波数"), number (p.x, 1) + " Hz");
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
    faceLabel (g, c, "POST", key.removeFromLeft (90), muted, 13);
    faceLabel (g, c, "-120", key.removeFromLeft (90), muted, 13);
    faceLabel (g, c, "-60", key.removeFromLeft (90), cyan, 13);
    faceLabel (g, c, "0  " + first.unit, key, gold, 13);
    return true;
}
