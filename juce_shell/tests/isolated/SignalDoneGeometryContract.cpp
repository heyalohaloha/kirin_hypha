#include "../../src/measure/SignalDoneGeometry.h"
#include <array>
#include <cassert>
#include <iostream>

using namespace hypha::measure_face;
struct Size { int w, h; };
constexpr std::array<Size, 4> points {{ {300,200}, {600,400}, {900,600}, {904,727} }};
int main()
{
    unsigned count = 0;
    for (const auto [editorWidth, editorHeight] : points)
        for (bool japanese : {false,true})
            for (int scale : {100,125,150,200})
                for (bool pins : {false,true})
                    for (int stage : {0,1,2}) // idle/lacking result, measuring, finished
                    {
                        const int w = editorWidth - 32, heading = w - 12;
                        const int tabs = std::min (w, std::max (144, std::min (210, w - 180)));
                        const int leading = std::min (124, w - tabs);
                        const int save = std::max (105, (japanese ? 60 : 77) * std::min (scale, 150) / 100 + 12);
                        const int plan = std::max (68, (japanese ? 27 : 40) * std::min (scale, 150) / 100 + 12);
                        const int offeredSave = stage == 2 ? save : 0;
                        const int offeredPins = pins ? 122 : 0;
                        const int usableMiddle = w - tabs - leading;
                        const auto top = signalDoneSlots (w, tabs, leading, offeredPins, heading, offeredSave, plan, true);
                        if (stage != 2) assert (! top.saveWidth && ! top.headerWidth);
                        else
                        {
                            assert (top.saveWidth + top.headerWidth == save);
                            if (top.headerWidth != 0)
                            {
                                assert (top.planWidth == 0); // PLAN yields, Save stays readable.
                                assert (heading - top.headerWidth >= 88);
                            }
                            if (top.saveWidth != 0)
                            {
                                assert (top.saveX >= leading);
                                assert (top.saveX + top.saveWidth <= w - tabs - offeredPins);
                            }
                        }
                        if (top.planWidth != 0)
                        {
                            assert (top.planWidth == plan && top.planX + plan <= w - tabs - offeredPins);
                            assert (top.planX >= leading + top.saveWidth);
                        }
                        if (stage == 2 && usableMiddle < save) assert (top.headerWidth != 0);
                        const int confirm = std::max (132, (japanese ? 97 : 101) * std::min (scale, 150) / 100 + 12);
                        const auto bottom = signalBottomSizes (heading, confirm, 58, pins ? 64 : 0);
                        assert (bottom.repeat == confirm);
                        assert (bottom.lock + bottom.toggle <= heading);
                        assert (bottom.repeat + (bottom.split ? 0 : bottom.lock + bottom.toggle) <= heading);
                        assert (editorHeight >= 200);
                        ++count;
                    }
    std::cout << count << " concrete SIGNAL slot cases; non-rendered text-width bounds\n";
}
