#include "../../src/signal/ReaperStoppedHostAlias.h"
using hypha::signal_product::reaper64WindowsLabel;
static_assert (reaper64WindowsLabel ("reaper64", true));
static_assert (reaper64WindowsLabel ("ReApEr64", true));
static_assert (reaper64WindowsLabel ("REAPER64.EXE", true));
static_assert (!reaper64WindowsLabel ("reaper64", false));
static_assert (!reaper64WindowsLabel ("reaper64.exe", false));
static_assert (!reaper64WindowsLabel ("reaper64FX", true));
static_assert (!reaper64WindowsLabel ("reaper64.exe.old", true));
static_assert (!reaper64WindowsLabel ("dir/reaper64", true));
static_assert (!reaper64WindowsLabel ("", true));
using hypha::signal_product::reaperVst3HostLabel;
static_assert (reaperVst3HostLabel ("REAPER", false) && reaperVst3HostLabel ("reaper", true));
static_assert (reaperVst3HostLabel ("ReApEr.ExE", true) && !reaperVst3HostLabel ("ReApEr.ExE", false));
static_assert (reaperVst3HostLabel ("reaper64", true) && !reaperVst3HostLabel ("reaper64", false));
static_assert (reaperVst3HostLabel ("reaper64.exe", true) && !reaperVst3HostLabel ("reaper64.exe", false));
static_assert (!reaperVst3HostLabel ("reaper64.exe.old", true) && !reaperVst3HostLabel ("dir/reaper", false));
static_assert (!reaperVst3HostLabel ("reaper_helper.exe", true) && !reaperVst3HostLabel ("", true));

int main() {}
