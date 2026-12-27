#pragma once

namespace hypha::reference_audition
{
// How far A may be lowered for a song that cannot reach it. The offer, its approval and the gain itself share this one
// limit: a song that would need more is never offered, so what was approved is always what is done.
inline constexpr double deepestAttenuationDb = -60.0;
}
