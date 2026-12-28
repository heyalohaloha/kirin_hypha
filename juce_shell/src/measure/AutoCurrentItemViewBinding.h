#pragma once
#include "AutoCurrentItemViewPoll.h"
#include <type_traits>
#include <utility>

namespace hypha::measure_face
{
// Only an existing ordinary POST reader may opt in. Keeping an overload for
// old processors gives no current label, not a fallback to readProductSnapshots.
template<class Processor, class Panel, class ExistingAllowed>
auto bindCurrentAutoItemView (Processor& p, Panel& panel, ExistingAllowed allowed, int)
    -> decltype (std::optional<current_item::ViewPoll> (p.readCurrentAutoItemForView (std::uint64_t {})), std::true_type {})
{
    panel.readCurrentAutoItem = [&p, allowed] (std::uint64_t generation)
        -> std::optional<current_item::ViewPoll> {
        if (! allowed()) return {};
        return p.readCurrentAutoItemForView (generation);
    };
    return {};
}
template<class Processor, class Panel, class ExistingAllowed>
void bindCurrentAutoItemView (Processor&, Panel&, ExistingAllowed, long) {}

template<class Processor, class Panel, class Allowed>
using OrdinaryCurrentBinding = decltype (bindCurrentAutoItemView (
    std::declval<Processor&>(), std::declval<Panel&>(), std::declval<Allowed>(), 0));
}
