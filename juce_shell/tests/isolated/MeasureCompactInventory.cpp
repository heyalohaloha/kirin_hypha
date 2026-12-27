#include "../../src/measure/MeasureCompactInventory.h"
#include <cassert>
#include <initializer_list>
using namespace hypha::measure_face;
int main()
{
    static_assert (categoryCount == 6 && categoryOverviewFits (90) && ! categoryOverviewFits (89));
    static_assert (compactCategoryOverview (180,49) && ! compactCategoryOverview (300,49));
    for (int rail : {105,180,231,300,450,600,900})
    {
        int menu=44, room=rail-menu, wanted=50+52+70+64+43;
        for (int w : {50,52,70,64,43})
        {
            int allocated=fitFooterSlot(w,room,wanted);
            assert(allocated>=0 && allocated<=room);
            room-=allocated; wanted-=w;
        }
        assert (menu+room<=rail && room>=0);
    }
}
