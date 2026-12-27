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
#include "../../src/measure/AutoCurrentItemViewBinding.h"
#include <cstdlib>
#include <functional>
#include <iostream>

using namespace hypha::measure_face;
using namespace hypha::measure_face::current_item;
static void check (bool ok, const char* why)
{
    if (! ok) { std::cerr << why << '\n'; std::exit (1); }
}
static ViewPoll poll (std::uint64_t serial, BodyKey key, std::uint64_t stamp,
                      Phase phase = Phase::active, unsigned ordinal = 9)
{
    return { serial, 1, {key,20,stamp,ordinal,phase,VisibleMode::autoMeasure},
        StatusInput {Item::Gain,key,20,stamp,ordinal,Tone{1016.,-1200}} };
}
struct Panel { std::function<std::optional<ViewPoll> (std::uint64_t)> readCurrentAutoItem; };
struct OldProcessor { };
struct PreparedProcessor
{
    ViewPoll packet;
    unsigned calls {};
    std::optional<ViewPoll> readCurrentAutoItemForView (std::uint64_t generation)
    {
        ++calls;
        return packet.viewGeneration == generation ? std::optional<ViewPoll> { packet } : std::nullopt;
    }
};

int main()
{
    const BodyKey first {1,2,10,11,7,8};
    const BodyKey resumed {1,2,12,13,9,10};
    const BodyKey next {1,2,14,15,9,10};
    ViewValue view;
    check (view.replace (true,20,1,poll(1,first,1)), "initial active ordinary item");
    check (! view.replace (true,20,1,poll(1,first,1)) && view.visible(), "same poll is idempotent");
    check (! view.replace (true,20,1,poll(2,first,2)) && view.visible(), "fresh frames, no text repaint");
    check (view.replace (true,20,1,poll(3,first,2,Phase::stopped)) && ! view.visible(), "explicit stop");
    check (! view.replace (true,20,1,poll(2,first,2)) && ! view.visible(), "late transport");
    check (! view.replace (true,20,1,poll(4,first,3)) && ! view.visible(), "retired take even in a new poll");
    check (! view.replace (true,20,1,poll(5,resumed,0,Phase::pending)) && ! view.visible(), "same-list resume preparation");
    check (view.replace (true,20,1,poll(6,resumed,1)) && view.visible(), "same-list new native take");
    auto wrong = poll (7, next, 1, Phase::active, 10);
    wrong.item = poll(6,resumed,1).item;
    check (view.replace (true,20,1,wrong) && ! view.visible(), "new expected scope, delayed previous item");
    check (view.replace (true,20,1,poll(8,next,1,Phase::active,10)), "new item now received");
    check (view.replace (true,20,1,{}) && ! view.visible(), "temporary read loss hides only the line");
    check (view.replace (true,20,1,poll(9,next,2,Phase::active,10)), "same live take returns after transient loss");
    check (view.retireCurrent (20) && ! view.visible(), "local ordinary terminal state retires visible take");
    check (! view.replace (true,20,1,poll(10,next,3,Phase::active,10)) && ! view.visible(), "no resurrection after terminal state");
    auto fourth = poll (11, {1,2,16,17,9,10}, 1, Phase::active,11);
    check (! view.replace (true,20,2,fourth) && ! view.visible(), "old display generation");
    fourth.viewGeneration = 2;
    check (view.replace (true,20,2,fourth), "new context with same saved list");
    check (view.replace (true,21,2,fourth) && ! view.visible(), "new visible list clears even a duplicate old poll");
    ++fourth.serial; fourth.expected.list = 21; fourth.item->list = 21;
    check (view.replace (true,21,2,fourth), "new visible list can adopt its independently observed scope");
    check (view.replace (false,21,2,fourth) && ! view.visible(), "leave AUTO");
    Panel oldPanel;
    OldProcessor old;
    bindCurrentAutoItemView (old,oldPanel,[]{return true;},0);
    check (! oldPanel.readCurrentAutoItem, "legacy processor has no substituted result reader");
    Panel panel;
    PreparedProcessor engine { fourth };
    bool allowed = false;
    bindCurrentAutoItemView (engine,panel,[&]{return allowed;},0);
    check (panel.readCurrentAutoItem && ! panel.readCurrentAutoItem (2) && engine.calls == 0,
        "existing display guard unchanged");
    allowed = true;
    check (panel.readCurrentAutoItem (2) && engine.calls == 1, "ordinary processor opt-in");
    std::cout << "quiet post-current view: 22 lifecycle and compatibility checks\n";
}
