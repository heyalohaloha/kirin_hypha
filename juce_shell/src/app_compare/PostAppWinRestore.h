#pragma once

#if defined (_WIN32)
namespace hypha::app_compare
{
// Called from a private MTA worker only. Does nothing while another POST
// instance owns the adjustment or when its identity cannot be confirmed.
void recoverWinAppVolume() noexcept;
}
#endif
