#pragma once

#include <utility>

namespace hypha::held_format
{
// Construct outside (and keep alive beyond) the callback fence. The fence
// protects transfer of the borrowed live pointer, not preparation or disposal.
template <typename Engine, typename Destroy>
struct DetachedEngine final
{
    explicit DetachedEngine (Destroy dispose) noexcept : destroy (dispose) {}
    DetachedEngine (const DetachedEngine&) = delete;
    DetachedEngine& operator= (const DetachedEngine&) = delete;
    ~DetachedEngine()
    {
        if (retired) destroy (retired);
        if (next) destroy (next);
    }

    void replace (Engine*& live) noexcept
    {
        // Single use. No reset() or destructor while the client holds its fence.
        retired = std::exchange (live, std::exchange (next, nullptr));
    }

    Engine* next = nullptr;
    Engine* retired = nullptr;

private:
    Destroy destroy;
};
} // namespace hypha::held_format
