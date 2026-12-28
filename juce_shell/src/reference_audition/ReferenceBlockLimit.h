#pragma once

namespace hypha::reference_audition
{
// Maximum whole audition callback. Keep the original A and all fade paths
// ready before rendering. Page availability remains an independent check.
inline constexpr int referenceBlockFrames = 32'768;
}
