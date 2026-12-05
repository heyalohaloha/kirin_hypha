#pragma once

namespace hypha
{
// B-125: absorb variable host blocks in storage prepared off the audio thread.
inline constexpr int kOversizeHeadroomFrames = 262144;

constexpr int preparedHostBlockFrames (int declaredFrames) noexcept
{
    return declaredFrames > kOversizeHeadroomFrames ? declaredFrames : kOversizeHeadroomFrames;
}
}
