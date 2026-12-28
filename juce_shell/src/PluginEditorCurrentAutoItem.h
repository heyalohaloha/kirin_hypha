#pragma once
#include "PluginEditor.h"
#include "measure/AutoCurrentItemViewBinding.h"
#include "measure/ScreenReaderActive.h"

namespace hypha::measure_face
{
// The overload for processors without a reader compiles silently and shows nothing.
#if ! defined (KIRIN_HYPHA_U07Q)
static_assert (std::is_same_v<OrdinaryCurrentBinding<KirinHyphaProcessorBase,
    ::hypha::observatory::View, bool (*)()>, std::true_type>, "ordinary processor must select current item binding");
#endif
}
