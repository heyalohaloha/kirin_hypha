#pragma once
// A response the take ended too early to settle is marked 64 (own path, sweep) or
// 128 (cross path, sweep group delay). Found on Pro Tools (2026-12-24): the screen
// side read any marked row as empty, so lines vanished and the M/S card read 2/31.
// The columns are not in a saved file, so they are written here in the same shape.
#include "MeasureAutoRealRun1223.h"
#include <cmath>
#include <iostream>

namespace hypha::tests
{
namespace stereo_tail_marks
{
using signal_product::NativeResult;
inline constexpr const char* ended = "The sweep ended before this frequency settled.";
inline double hzAt (std::size_t i) { return 20. * std::pow (1000., double (i) / 30.); }
// Every broken reading is named, not only the first one.
inline int broken = 0;
inline void check (bool ok, const char* what)
{
    if (ok) return;
    std::cout << "stereo tail marks: " << what << '\n';
    ++broken;
}
// bit 1 present, 2 own gain, 4 cross gain, 8 leakage, 16 / 32 own / cross phase.
inline void stereoRows (NativeResult& p)
{
    for (std::size_t i = 0; i < 31; ++i)
    {
        auto& r = p.curve[i];
        r = {};
        r[1] = hzAt (i);
        r[2] = r[4] = 1.;
        r[10] = 1.;
        if (i < 2) r[0] = 63.;               // both directions settled
        else r[0] = 1. + 2. + 16. + 128.;    // the cross path was still ringing
        if (p.kind == 35 && i == 30) r[0] = 1. + 64. + 128.; // Side: its own path too
    }
}
inline void sweepRows (NativeResult& p)
{
    for (std::size_t i = 0; i < 32; ++i)
    {
        auto& r = p.curve[i];
        r = {};
        r[0] = 1. + 2. + 4. + 8. + 16.;
        r[1] = i < 31 ? hzAt (i) : 0.;
        r[2] = 0.5;
        r[5] = double (i);                   // time, ms
        r[7] = 1.;
        if (i == 29 || i == 30) r[0] = 1. + 4. + 8. + 16. + 64.; // no response, time kept
        if (i == 28) r[0] += 128.;           // phase holds, group delay does not
    }
}
inline void pinkRows (NativeResult& p)
{
    for (std::size_t i = 0; i < 31; ++i)
    {
        auto& r = p.curve[i];
        r = {};
        r[0] = 1. + 16. + 32.;
        r[1] = hzAt (i);
        r[2] = 0.99;
    }
}
inline void fill (NativeResult& p)
{
    if (p.kind >= 32 && p.kind <= 35) stereoRows (p);
    else if (p.kind == 23) sweepRows (p);
    else if (p.kind == 13) pinkRows (p);
}
inline const measure_face::ResultSeries* line (const measure_face::SignalSnapshot& s, const juce::String& name)
{
    for (const auto& r : s.results) if (r.reference == name) return &r;
    return nullptr;
}
inline std::size_t values (const measure_face::ResultSeries& r)
{
    std::size_t n = 0;
    for (const auto& b : r.bins) n += b.coherent ? 1u : 0u;
    return n;
}
inline int run()
{
    using namespace signal_product;
    using measure_face::Metric;
    using measure_face::ResultSeries;
    const auto view = real_run_1223::view (nullptr, fill);
    bool ms = false; // the one stereo card ends on the later pair, M/S
    for (const auto& row : view.rows)
    {
        if (row.reading.startsWith ("L/R ") || row.reading.startsWith ("M/S "))
            std::cout << "stereo card: " << row.reading << '\n';
        ms |= row.reading.startsWith ("M/S 30/31");
    }
    check (ms, "AUTO card: M/S counts all but the one unsettled reading");

    const auto open = [&] (unsigned recipe)
    {
        for (const auto& p : view.points)
            if (p.selection.recipeCode == recipe)
            {
                measure_face::SignalSnapshot s;
                s.selection = p.selection;
                if (recipe == 23) spectral::expose (view, s, p);
                else matrix_read::expose (view, s, p);
                return s;
            }
        return measure_face::SignalSnapshot {};
    };
    // SIGNAL: the same lines open from either item of the pair.
    for (const unsigned recipe : { 34u, 35u })
    {
        const auto s = open (recipe);
        const auto* side = line (s, "S>S");
        const auto* diff = line (s, "M-S GAIN");
        const auto* cross = line (s, "M>S");
        check (side && side->bins.size() == 31 && values (*side) == 30 && side->bins[30].missingReason == ended,
               "STEREO line (SIGNAL view): own line keeps its values and says why the last one is missing");
        check (diff && values (*diff) == 30 && diff->bins[30].missingReason == ended,
               "STEREO line (SIGNAL view): difference line keeps its values and says why the last one is missing");
        check (cross && values (*cross) == 2 && cross->bins[10].missingReason == ended,
               "STEREO line (SIGNAL view): cross line says the sweep ended, not that no axis qualifies");
    }
    const auto sweep = open (23);
    const auto of = [&] (Metric metric) -> const ResultSeries*
    {
        for (const auto& r : sweep.results) if (r.metric == metric) return &r;
        return nullptr;
    };
    const auto* response = of (Metric::responseDb);
    check (response && response->bins.size() == 31 && values (*response) == 29
               && response->bins[29].missingReason == ended && response->bins[30].missingReason == ended,
           "SWEEP line: response keeps 29 values and says why two are missing");
    const auto* delay = of (Metric::delayMs);
    check (delay && delay->bins.size() == 31
               && delay->bins[28].missingReason == "The three takes do not agree on one group delay.",
           "SWEEP line: group delay says why one reading is missing");
    const auto* wave = of (Metric::impulse);
    check (wave && wave->bins.size() == 32 && values (*wave) == 32,
           "SWEEP line: time lines are not cut at the first unsettled frequency");
    if (broken == 0) std::cout << "stereo tail marks: passed\n";
    return broken == 0 ? 0 : 1;
}
}
}
