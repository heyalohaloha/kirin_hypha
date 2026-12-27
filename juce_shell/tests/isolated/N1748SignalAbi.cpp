#include "kirin_hypha_measure_signal_ffi.h"
#include <cstddef>
#include <iostream>
#include <type_traits>
#define CHECK(field,offset) static_assert(offsetof(KirinSignalRtFacts,field)==offset)
static_assert(std::is_standard_layout_v<KirinSignalRtFacts>);
static_assert(sizeof(KirinSignalRtFacts)==112&&alignof(KirinSignalRtFacts)==8);
CHECK(prepare_epoch,0);CHECK(route_plan,8);CHECK(route_prepare_epoch,16);CHECK(exact_pair,24);
CHECK(callback_ns,32);CHECK(clock_id,40);CHECK(clock_epoch,48);CHECK(capture_offset,56);
CHECK(render_position,64);CHECK(project_position,72);CHECK(rate_hz,80);CHECK(buffer_frames,84);
CHECK(frames,88);CHECK(input_peak,92);CHECK(wrapper,96);CHECK(precision,97);CHECK(channels,98);
CHECK(transport,99);CHECK(recording,100);CHECK(offline,101);CHECK(bypassed,102);
CHECK(render_source,103);CHECK(position_valid,104);CHECK(peak_valid,105);CHECK(output_reserved,106);
int main(){std::cout<<"KirinSignalRtFacts C ABI size=112 align=8 fields=25 offsets PASS\n";}
