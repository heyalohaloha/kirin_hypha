#include "../src/measure/AutoRunComparisonFrequency.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <string_view>
using namespace hypha::measure_face::auto_comparison;
namespace
{
using P = FrequencyPlot::State;
void check(bool ok, std::string_view label) { assert(ok); std::cout << "ok " << label << '\n'; }
Compared gain(double hz, double input = -24., double a = 0., double b = 6., const char* ch = "both")
{
    return {{11,0,3,ch,Category::amplitude,Unit::dB,hz,input,8192,1}, a, b, b-a};
}
Result base()
{
    Result r;
    r.state = Result::State::ready;
    r.rows = {gain(4000, -24, 1., 4.), gain(250, -24, 3., 2.), gain(1000, -24, 2., 2.)};
    return r;
}
}
int main()
{
    auto r = base();
    const auto compact = makeFrequencyPlot(r,300,200);
    check(compact.state == P::ready && compact.points.size() == 3 && compact.selected->inputDbfs == -24,
          "real narrow slice at 300x200");
    const auto large = makeFrequencyPlot(r,600,400);
    check(large.state == P::ready && large.plotWidth == compact.plotWidth + 300
          && large.points[1].hz == compact.points[1].hz, "width changes geometry, not data");
    check(compact.points[0].hz == 250 && compact.points[2].hz == 4000
          && std::abs(compact.points[1].x - (46 + 232./2)) < 1e-12, "fixed logarithmic Hz axis");
    check(compact.points[1].aDb == 2. && compact.points[1].bDb == 2.
          && compact.points[1].deltaDb == 0. && compact.points[1].y == 93.,
          "observed equality is zero, at centre");
    check(compact.points[0].deltaDb == -1. && compact.points[2].deltaDb == 3.
          && compact.points[0].y > compact.points[1].y && compact.points[2].y < compact.points[1].y,
          "signed B minus A, not absolute ranking");
    r.rows.erase(r.rows.begin() + 2);
    const auto gap = makeFrequencyPlot(r,300,200);
    check(gap.points.size() == 2 && gap.points.front().hz == 250 && gap.points.back().hz == 4000,
          "no synthetic bin at absent middle Hz");
    check(makeFrequencyPlot(r,279,125).state == P::compactText
          && makeFrequencyPlot(r,280,124).state == P::compactText
          && makeFrequencyPlot(r,280,125).state == P::ready, "compact fallback exact boundary");
    r.rows.push_back(gain(4000,-12)); r.rows.push_back(gain(250,-12));
    check(makeFrequencyPlot(r,300,200).state == P::chooseSlice, "two input levels demand explicit choice");
    const FrequencySlice ordinary {"both",3,1,8192,-24};
    const auto picked = makeFrequencyPlot(r,300,200,ordinary);
    check(picked.state == P::ready && picked.selected->inputDbfs == -24 && picked.points.size() == 2,
          "selected input level cannot borrow other-level points");
    auto absent = ordinary; absent.channel = "right";
    check(makeFrequencyPlot(r,300,200,absent).state == P::chooseSlice, "missing channel request does not fall back");
    absent.inputDbfs = std::numeric_limits<double>::quiet_NaN();
    check(makeFrequencyPlot(r,300,200,absent).state == P::chooseSlice, "non-finite request never enters float lookup");
    r = base(); r.rows.push_back(gain(1000));
    check(makeFrequencyPlot(r,300,200).points.size() == 2, "ambiguous duplicate Hz discarded");
    r = base(); r.rows[0].key.unit = Unit::samples; r.rows[1].key.recipe = 12;
    check(makeFrequencyPlot(r,300,200).state == P::noComparablePoints, "samples and static recipe never form frequency plot");
    r = base(); r.rows[0].delta = -42.; r.rows[1].b = std::numeric_limits<double>::infinity();
    check(makeFrequencyPlot(r,300,200).state == P::noComparablePoints, u8"mismatched B−A / infinite result rejected");
    r = base(); r.rows[0].key.frames++; r.rows[1].key.waveform++;
    check(makeFrequencyPlot(r,300,200).state == P::noComparablePoints, "different program length or waveform cannot fill series");
    r = base(); r.state = Result::State::sameRun;
    check(makeFrequencyPlot(r,300,200).points.empty(), "unaccepted pair has no chart");
}
