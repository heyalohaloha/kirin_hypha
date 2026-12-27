#pragma once
#include <array>
#include <cstdint>
namespace hypha::reference_ui
{
struct State;
struct WatchCompareFacts
{
    std::uint8_t scope = 0, level = 0;
    std::array<double, 37> values {};
};
WatchCompareFacts watchCompareFacts (const State&);
}
