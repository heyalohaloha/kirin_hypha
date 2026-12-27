#include "HyphaUiWriteQueue.h"

#if defined(_WIN32)
 #include <windows.h>
#elif defined(__APPLE__)
 #include <dlfcn.h>
#endif

namespace hypha::ui_write
{
bool pinThisModule()
{
   #if defined(_WIN32)
    HMODULE self=nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&pinThisModule),&self)!=0;
   #elif defined(__APPLE__)
    Dl_info info{};
    return dladdr(reinterpret_cast<const void*>(&pinThisModule),&info)!=0
        && info.dli_fname && dlopen(info.dli_fname,RTLD_LAZY|RTLD_LOCAL)!=nullptr;
   #else
    return false;
   #endif
}
}
