#pragma once
#include <unistd.h>
namespace hypha::app_compare::mac
{
class TapShutdown
{
    bool fenced = true;
public:
    template<class Destroy>
    bool stop(bool hasProc, Destroy destroy) noexcept
    {
        if (fenced && hasProc) fenced = destroy();
        return fenced;
    }
};
inline void requireTapFence(bool fenced) noexcept
{
    if (!fenced) ::_exit(70);
}
}
