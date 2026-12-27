#include <cstdint>
#include <iostream>
using Word=std::uint64_t; enum class WitnessObservation { quiet,heard };struct F{Word tick{},prepare{},positionValid{},wrapper{},source{},rate{},channels{},precision{},frames{},render{},transport{},recording{},offline{},bypass{},busy{};};
int main(){F f{}; auto input=WitnessObservation::quiet;f.tick=1000000000;f.prepare=1;f.positionValid=1;f.source=2;f.frames=480;f.transport=1;f.recording=1;
#ifdef FIXTURE_SHAPE
f.wrapper=1;f.rate=48000;f.channels=2;f.precision=32;
#endif
const auto expectedSource = f.wrapper == 1 ? 2 : f.wrapper == 2 ? 1 : 3;

        const bool usable = (input == WitnessObservation::quiet || input == WitnessObservation::heard)
            && f.tick && f.prepare && f.positionValid == 1
            && f.wrapper >= 1 && f.wrapper <= 3 && f.source == expectedSource
            && f.rate >= 8000 && f.rate <= 384000 && (f.channels == 1 || f.channels == 2)
            && (f.precision == 32 || f.precision == 64)
            && f.frames && f.frames <= 4096 && f.render >= 0 && f.render <= INT64_MAX - f.frames
            && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;

std::cout<<"usable="<<usable<<"\n";return !usable;}
