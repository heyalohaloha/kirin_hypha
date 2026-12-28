#pragma once
#if defined (_WIN32)
#include <functional>
#include <utility>

namespace hypha::app_compare
{
// Some hosts end their process without deleting their plugins (Sonar does, even
// on a normal quit), so no destructor gives the app its own level back. Their
// main window is still destroyed first, on the thread that made it: this tells
// the owner at that moment, and when Windows signs the user out or shuts down.
// Message thread only. It hooks that one thread, and only while it is armed.
class WinHostWindowWatch
{
public:
    explicit WinHostWindowWatch (std::function<void()> whenHostCloses) : closing (std::move (whenHostCloses)) {}
    ~WinHostWindowWatch() { disarm(); }
    WinHostWindowWatch (const WinHostWindowWatch&) = delete;
    WinHostWindowWatch& operator= (const WinHostWindowWatch&) = delete;

    void arm() noexcept;
    void disarm() noexcept;

private:
    // Window handles are held as untyped pointers; the Windows calls are in WinHostWindowWatch.cpp.
    static void tell (void* closed) noexcept;
    struct Hook;

    const std::function<void()> closing;
    void* window = nullptr;
};
}
#endif
