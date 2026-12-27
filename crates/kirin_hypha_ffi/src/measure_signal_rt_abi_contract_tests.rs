use super::KirinSignalRtFacts;
use std::mem::{align_of, offset_of, size_of};

#[test]
fn n1748_signal_rt_facts_abi_offsets_match_c_header() {
    assert_eq!(size_of::<KirinSignalRtFacts>(), 112);
    assert_eq!(align_of::<KirinSignalRtFacts>(), 8);
    macro_rules! check {
        ($($field:ident:$offset:expr),* $(,)?) => {
            $(assert_eq!(offset_of!(KirinSignalRtFacts,$field),$offset,stringify!($field));)*
        };
    }
    check!(prepare_epoch:0,route_plan:8,route_prepare_epoch:16,exact_pair:24,callback_ns:32,
        clock_id:40,clock_epoch:48,capture_offset:56,render_position:64,project_position:72,
        rate_hz:80,buffer_frames:84,frames:88,input_peak:92,wrapper:96,precision:97,
        channels:98,transport:99,recording:100,offline:101,bypassed:102,render_source:103,
        position_valid:104,peak_valid:105,output_reserved:106);
}
