#pragma once
// JUCE を組み込まない試験の target からも読むので、ここは OS の口だけで書く。
#if defined(_WIN32)
// windows.h をここへ持ち込まない（min/max などの置き換えを避ける）。宣言は SDK と同じ形。
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
extern "C" __declspec(dllimport) long __stdcall SetThreadDescription (void*, const wchar_t*);
#else
 #include <pthread.h>
#endif

namespace hypha
{
// 測る道具で「どの thread が何の役か」を読むための名（英字 15 字まで）。thread の中で、走り始めに呼ぶ。
// Audio Thread からは呼ばない。
inline void nameThisThread (const char* name) noexcept
{
   #if defined(_WIN32)
    wchar_t wide[16] {};
    for (int i = 0; i < 15 && name[i] != 0; ++i) wide[i] = static_cast<wchar_t> (name[i]);
    SetThreadDescription (GetCurrentThread(), wide);
   #elif defined(__APPLE__)
    pthread_setname_np (name);
   #else
    pthread_setname_np (pthread_self(), name);
   #endif
}
}
