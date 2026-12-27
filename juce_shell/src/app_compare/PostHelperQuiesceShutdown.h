#pragma once
namespace hypha::app_compare
{
// Destruction is off the audio thread. Closing an owner withdraws its
// non-DAW selection before a wait; the existing reader/child fence is later.
template<class Cancel, class SelectDaw, class Wake, class Join>
void quiescePostHelperBeforeJoin (Cancel cancel, SelectDaw selectDaw, Wake wake, Join join)
{
    cancel();
    selectDaw();
    wake();
    join();
}
}
