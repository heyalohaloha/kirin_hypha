use super::*;

#[test]
fn observed_quiet_return_never_shorter_than_the_fixed_960_condition_window() {
    let mut count = 0;
    for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
        for block in [32_u32, 64, 128, 512, 2048] {
            for delay in [0_u32, 1, 63, 64, 1023, 4096, 16384, 48000] {
                for extra in [0_u32, 10, 250, 500] {
                    let tail =
                        u64::from(delay) + (u64::from(rate) * u64::from(extra)).div_ceil(1000);
                    // Independently model exact callback quantization of the quiet limit.
                    let quiet = (u64::from(rate) * 11 / 10 + u64::from(delay))
                        .max(tail + u64::from(rate) / 4);
                    let observed = ((tail + quiet).div_ceil(u64::from(block)) * u64::from(block))
                        .min(u64::from(rate) * 2) as f64
                        / f64::from(rate);
                    let expected = if tail > u64::from(rate) {
                        FIRST_RETURN
                    } else {
                        observed
                    };
                    let predicted = if tail > u64::from(rate) {
                        FIRST_RETURN
                    } else {
                        observed_repeat_return_seconds(rate, block, delay, tail as i64).unwrap()
                    };
                    assert!(
                        predicted + 1e-12 >= expected,
                        "{rate} {block} {delay} {tail} {predicted} < {expected}"
                    );
                    assert!(predicted <= expected * 1.1 + 1e-12);
                    count += 1;
                }
            }
        }
    }
    assert_eq!(count, 960);
}
