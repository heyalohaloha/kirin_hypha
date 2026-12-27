#if defined(HYPHA_VALIDATE_ACTUAL_AUTO_READER)
#include "../../src/PluginProcessor.h"
#include "../../src/measure/AutoCurrentItemViewBinding.h"
#include <functional>
struct ActualBindingPanel {
    std::function<std::optional<hypha::measure_face::current_item::ViewPoll> (std::uint64_t)> readCurrentAutoItem;
};
static_assert (std::is_same_v<hypha::measure_face::OrdinaryCurrentBinding<KirinHyphaProcessorBase,
    ActualBindingPanel, bool (*)()>, std::true_type>);
#endif
#include "../../src/measure/AutoCurrentItemViewPoll.h"
#include <cstdlib>
using namespace hypha::measure_face::current_item;

int main()
{
    const BodyKey native{3,4,5,6,7,8};
    const StatusInput input{Item::Gain,native,12,42,4,Tone{1000.,-1800}};
    ExpectedInput expected{native,12,42,4,Phase::active,VisibleMode::autoMeasure};
    ViewValue v;
    if (!v.replace(true,12,3,ViewPoll{1,3,expected,input})) return EXIT_FAILURE;
    // Preparation starts before a sideband is delivered: an old stored item
    // is not a valid current screen fact, while ETA is a separate view field.
    if (v.visibleDuringBody(false,12) || v.visibleDuringBody(true,13) || v.visibleDuringBody(true,0))
        return EXIT_FAILURE;
    const auto item = v.visibleDuringBody(true,12);
    if (!item || item->item != Item::Gain || !item->tone) return EXIT_FAILURE;
    if (!v.replace(true,12,3,ViewPoll{2,3,expected,{}}) || v.visibleDuringBody(true,12))
        return EXIT_FAILURE;
    if (v.replace(true,12,3,ViewPoll{1,3,expected,input}) || v.visibleDuringBody(true,12))
        return EXIT_FAILURE; // expired evidence must not reappear after an explicit empty observation
    if (!v.replace(true,12,3,ViewPoll{3,3,expected,input}) || !v.visibleDuringBody(true,12))
        return EXIT_FAILURE; // a new accepted observation of the same take is not blocked
    return EXIT_SUCCESS;
}
