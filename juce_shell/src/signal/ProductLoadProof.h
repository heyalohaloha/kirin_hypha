#pragma once
#include <cstdint>
namespace hypha::signal_product::load_proof
{
// Capture facts only; the caller cannot infer exclusivity of other host work.
inline unsigned edge(std::uint64_t preThread,std::uint64_t postThread,
                     std::uint64_t start,std::uint64_t end,
                     std::uint64_t previousEnd,std::uint64_t nextStart,
                     std::uint32_t preFrames,std::uint32_t postFrames,
                     std::uint32_t preRate,std::uint32_t postRate) noexcept
{
    if(!preThread||preThread!=postThread)return 2u;
    if(!start||end<=start||!preFrames||preFrames!=postFrames||preRate<8000||preRate>384000
       ||preRate!=postRate||(previousEnd&&nextStart<=previousEnd))return 5u;
    return 0u;
}
}
