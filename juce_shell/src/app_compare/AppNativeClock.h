#pragma once
#include <cstdint>

namespace hypha::app_compare
{
std::uint64_t appCallbackNanos() noexcept;
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
inline thread_local std::uint64_t testAppWriteDelay {};
#endif
}
