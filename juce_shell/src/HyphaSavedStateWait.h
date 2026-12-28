#pragma once

/**
    How long a newly prepared processor waits for the state its project saved.

    A processor that begins writing first gets an ID of its own, and a POST that waits for exactly the
    saved PRE never finds it again. Inside the process macOS runs Audio Units in (Logic on Apple silicon),
    the state of a plug-in that is not on screen arrives seconds after its prepare: 3.5 s in a small project.
    A plug-in on screen has its state within a tenth of a second, so a window seen for longer than the
    slowest state observed belongs to a new insert. A running transport means the project is already open.
*/
namespace hypha::saved_state_wait
{
struct Facts
{
    bool isolatedAudioUnit = false; // every other host answers within the grace period prepare grants
    double waitedMs = 0.0;          // since the first prepare
    double windowMs = -1.0;         // since its window was first seen, closed again or not; negative before
    bool playing = false;
};

inline constexpr double windowGraceMs = 4000.0, playingWindowGraceMs = 1500.0;
inline constexpr double playingGraceMs = 10000.0, longestMs = 120000.0;

constexpr bool over (const Facts& facts) noexcept
{
    return ! facts.isolatedAudioUnit || facts.windowMs >= (facts.playing ? playingWindowGraceMs : windowGraceMs)
        || facts.waitedMs >= (facts.playing ? playingGraceMs : longestMs);
}
}
