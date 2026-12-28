#include "../../src/measure/AutoRunComparison.h"
#include <limits>
namespace hypha::measure_face::auto_comparison
{
bool ordinaryComparisonTopFiveContract()
{
    Condition cond {"TEST HOST","VST3",48000,128,2};
    Run a {1,cond,true,{}}, b {2,cond,true,{}};
    auto row = [] (double hz, Unit u = Unit::dB) {
        return Observation {{11,0,1,"stereo",Category::amplitude,u,hz,-18.,48000,1,{}},
                            static_cast<std::uint64_t> (hz),1,0.};
    };
    const auto insert = [&](double hz, double gain, Unit unit = Unit::dB) {
        auto p = row(hz,unit), q = p;
        q.value = gain;
        a.ordinary.push_back (p); b.ordinary.push_back (q);
    };
    insert (100, -10.); insert (200, 7.); insert (300, -5.); insert (400, 4.);
    insert (600, 3.); insert (500, -3.); insert (700, 0.);
    insert (800, 10000., Unit::samples);
    insert (900, 100.); b.ordinary.back().value.reset();
    insert (1000,std::numeric_limits<double>::infinity());
    auto result = compare (a,b);
    // Ordinary comparison owns the proof; display order is invariant to packaging order.
    std::reverse (result.rows.begin(),result.rows.end());
    if (result.cards[1].unavailable != 2 || result.cards[1].matched != 8) return false;
    const auto top = largestByUnit (result, Unit::dB, 99);
    if (top.size() != 5 || top[0].key.hz != 100 || top[1].key.hz != 200
        || top[2].key.hz != 300 || top[3].key.hz != 400 || top[4].key.hz != 500
        || top[4].delta != -3. || ! largestByUnit (result, Unit::dB, 0).empty()) return false;
    const auto samples = largestByUnit (result,Unit::samples);
    if (samples.size() != 1 || samples.front().delta != 10000.) return false;
    const auto zero = std::find_if(result.rows.begin(),result.rows.end(),[](const auto& value) {
        return value.key.hz == 700 && value.delta == 0.;
    });
    if (zero == result.rows.end()) return false;
    if (noLevelDifference (result)) return false;
    auto unchanged = compare(a, a);
    if (noLevelDifference (unchanged)) return false;
    Run same = a; same.id = 3;
    unchanged = compare(a, same);
    if (!noLevelDifference (unchanged)) return false;
    // An unqualified row is not a numeric zero. Other qualified dB rows
    // may still be described specifically as comparable points.
    same.ordinary[0].value.reset();
    if (!noLevelDifference (compare(a, same))) return false;
    same.ordinary = { row(800,Unit::samples) };
    if (noLevelDifference (compare(a, same))) return false;
    same = a; same.id=3; same.ordinary[0].value = 0.00001;
    if (noLevelDifference (compare(a, same))) return false;
    result.state = Result::State::differentCondition;
    return largestByUnit (result,Unit::dB).empty() && !noLevelDifference (result);
}
}
