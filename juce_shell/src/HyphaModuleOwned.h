#pragma once
#include <memory>

#if defined (_WIN32)
// Exported by ntdll on every supported Windows, and linked directly: nothing may be loaded or looked
// up while the DLL is being detached.
extern "C" __declspec (dllimport) unsigned char __stdcall RtlDllShutdownInProgress();
 #pragma comment (lib, "ntdll")
#endif

namespace hypha
{
// True only while Windows runs the DLL's static destructors because the host process is ending. Every
// other thread has already been stopped there, wherever it was.
inline bool processIsEnding() noexcept
{
   #if defined (_WIN32)
    return RtlDllShutdownInProgress() != 0;
   #else
    return false;
   #endif
}

// Holds a module-lifetime object that owns threads. When the module ends normally it is destroyed and
// its threads are joined. When Windows is ending the process it is left alone: its threads are gone,
// and taking a lock that one of them held would keep the host from closing.
template <typename T>
class ModuleOwned
{
public:
    ModuleOwned() : object (std::make_unique<T>()) {}
    ~ModuleOwned() { if (processIsEnding()) (void) object.release(); }
    ModuleOwned (const ModuleOwned&) = delete;
    ModuleOwned& operator= (const ModuleOwned&) = delete;
    T& operator*() const noexcept { return *object; }

private:
    std::unique_ptr<T> object;
};
}
