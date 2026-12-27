// Included by AutoResponseHeroCases.h inside its namespace: the sweep's added
// frequencies on the response figure. Gains are the formula of two digital
// bells at 48 kHz (1 kHz +6 dB Q 1 and 17.5 kHz +6 dB Q 4).
namespace added_points
{
inline constexpr std::array<double, 6> hz {{ 13000.12207, 16500.0, 17500.122, 18499.878, 19000.122, 20700.073 }};
inline double bell (double f, double f0, double q, double db)
{
    const double fs = 48000., a = std::pow (10., db / 40.), w0 = juce::MathConstants<double>::twoPi * f0 / fs;
    const double w = juce::MathConstants<double>::twoPi * f / fs, al = std::sin (w0) / (2. * q);
    const auto power = [w] (double b0, double b1, double b2) {
        const auto re = b0 + b1 * std::cos (w) + b2 * std::cos (2. * w), im = b1 * std::sin (w) + b2 * std::sin (2. * w);
        return re * re + im * im;
    };
    return 10. * std::log10 (power (1. + al * a, -2. * std::cos (w0), 1. - al * a)
                             / power (1. + al / a, -2. * std::cos (w0), 1. - al / a));
}
inline double chain (double f) { return bell (f, 1000., 1., 6.) + bell (f, 17500., 4., 6.); }
inline AutoSnapshot list (bool withAdded, int missing = -1)
{
    std::array<double, 31> response {};
    for (std::size_t i = 0; i < 31; ++i) response[i] = chain (sweepHz[i]);
    auto out = quickList (response, bellTones);
    if (! withAdded) return out;
    for (std::size_t i = 0; i < hz.size(); ++i)
    {
        const bool cut = int (i) == missing;
        out.points[0].added.push_back ({ cut ? 65. : 3., hz[i], 0., 0., 0., 0., 0., cut ? 0. : chain (hz[i]), 0., 0., 0. });
        out.points[1].added.push_back ({ 17., hz[i], 0.999, 0., 0., 0., 0., 0., 0., 0., 0. });
    }
    return out;
}
inline void verify()
{
    using ::require;
    const auto before = response_hero::figure (list (false)), after = response_hero::figure (list (true));
    // Five of the six are inside the 20 Hz to 20 kHz scale at 48 kHz.
    KIRIN_REQUIRE (before.planned == 31 && after.planned == 36 && after.measured == 36 && after.runs.size() == 1);
    for (const auto& dot : before.runs.front())
        KIRIN_REQUIRE (std::any_of (after.runs.front().begin(), after.runs.front().end(),
                                    [&] (const auto& d) { return d.hz == dot.hz && d.db == dot.db; }));
    KIRIN_REQUIRE (std::is_sorted (after.runs.front().begin(), after.runs.front().end(),
                                   [] (const auto& a, const auto& b) { return a.hz < b.hz; }));
    // One that was not measured breaks the line; it is never bridged.
    const auto holed = response_hero::figure (list (true, 2));
    KIRIN_REQUIRE (holed.planned == 36 && holed.measured == 35 && holed.runs.size() == 2);
    // A reading joins only the sweep it came from.
    auto read = std::make_unique<signal_product::NativeAddedPoints>();
    read->version = 1; read->bytes = sizeof (signal_product::NativeAddedPoints); read->count = 6;
    read->receipt = 999; read->plan = 2;
    auto target = list (false);
    signal_product::spectral::attachAdded (target, std::make_unique<signal_product::NativeAddedPoints> (*read));
    KIRIN_REQUIRE (target.points[0].added.empty() && target.points[1].added.empty());
    read->receipt = target.points[0].trial;
    signal_product::spectral::attachAdded (target, std::move (read));
    KIRIN_REQUIRE (target.points[0].added.size() == 6 && target.points[1].added.empty());
}
}
