#pragma once
namespace hypha::signal_product::controller_plan
{
constexpr const char* sessionWrapper (unsigned wrapper) noexcept
{
    switch (wrapper)
    {
        case 1: return "AU";
        case 2: return "VST3";
        case 3: return "AAX";
        default: return nullptr;
    }
}
}
