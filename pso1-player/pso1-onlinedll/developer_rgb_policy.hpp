#pragma once
#include <cstdint>
namespace PsoDeveloperRGB {
struct Color { float r,g,b; };

inline Color At(std::uint64_t milliseconds) {
    const float hue=static_cast<float>(milliseconds%8000u)*6.0f/8000.0f;
    const int sector=static_cast<int>(hue);
    const float f=hue-static_cast<float>(sector);
    constexpr float low=0.12f,high=1.0f;
    const float up=low+(high-low)*f,down=high-(high-low)*f;
    switch(sector){
        case 0:return {high,up,low};
        case 1:return {down,high,low};
        case 2:return {low,high,up};
        case 3:return {low,down,high};
        case 4:return {up,low,high};
        default:return {high,low,down};
    }
}
}
