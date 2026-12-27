#include "../src/HyphaTimeLatestValue.h"
#include <cassert>
#include <vector>
struct Row { unsigned generation, run_id; double value; };
int main()
{
    std::vector<Row> rows;
    auto latest = [&]{ return hypha::time_history::latestValueInRun (rows, [](auto& row){return row.value;}); };
    assert (! latest());
    rows.push_back ({1, 1, -21}); rows.push_back ({1, 1, NAN});
    assert (latest() && *latest() == -21);
    rows.push_back ({1, 2, NAN}); assert (! latest());
    rows.push_back ({1, 2, -14}); assert (latest() && *latest() == -14);
    rows.push_back ({2, 2, NAN}); assert (! latest());
}
