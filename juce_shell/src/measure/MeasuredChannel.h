#pragma once
#include <cstdint>
namespace hypha::measure_face
{
// Only accepted route geometry, never infer from the stimulus name.
inline constexpr const char* measuredChannel(std::uint32_t kind,std::uint8_t channels) noexcept
{
    if(kind==44 || kind==0 || kind==36 || kind==48)return "";
    if(channels==1)return kind>=32 && kind<=35 ? "" : "MONO";
    if(channels!=2)return "";
    switch(kind){
        case 14:case 17:return "L/R max";
        case 16:return "L+R";
        case 32:return "L"; case 33:return "R"; case 34:return "MID"; case 35:return "SIDE";
        case 10:case 11:case 12:case 13:case 15:case 19:case 20:case 21:case 22:case 23:
        case 25:case 26:case 27:case 28:case 29:case 30:case 37:case 38:case 39:case 40:case 41:
        case 42:case 45:case 46:case 47:case 49:return "L";
        default:return "";
    }
}
}
