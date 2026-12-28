// Pure selection contract, no host, filesystem or process changes.
#include "../EditorOrdinaryLayoutSlices.h"
#include <iostream>
using namespace hypha::tests::editor_product::ordinary_layout;
int main()
{
    bool exact = true;
    int included = 0;
    for (std::size_t preset=0;preset<presetCount;++preset)
        for (std::size_t page=0;page<pageCount;++page)
        {
            int count = 0;
            for (const auto& slice : slices)
                count += includes (slice,preset,page);
            exact &= includes (full,preset,page) && count==1;
            included += count;
        }
    for (const auto& item : slices)
        exact &= find (item.option)==&item;
    exact &= find ("no-such-slice")==nullptr;
    exact &= ! includes (full,presetCount,0) && !includes (full,0,pageCount);
    std::cout << included << " layout cells each once; " << (exact ? "PASS" : "FAIL") << '\n';
    return exact && included==15 ? 0 : 1;
}
