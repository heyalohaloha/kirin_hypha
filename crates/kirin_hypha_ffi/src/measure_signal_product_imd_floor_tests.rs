//! SMPTE／TwinTone：歪みを足さない線は「測れる限界以下」、本当に途中で動く線は今の理由のまま。
//! Windows の Sonar・Cubase で、何も挟まない線が「値が動いた」になった例の番。
use super::*;

/// (total_state, total_reason)：(0, 1) が「測れる限界以下」。
const BELOW_FLOOR: (u32, u32) = (0, 1);

fn run(purpose: u32, line: &str, fx: Option<window::Fx>) -> ((u32, u32), f64) {
    let (screen, file) = save_through(purpose, fx);
    assert!(file.is_some(), "{purpose} {line}: no save");
    let state = (screen.levels[0][0] as u32, screen.levels[0][1] as u32);
    println!(
        "IMD_LINE\t{purpose}\t{line}\tstate={state:?}\tlow={:.4}\tvalue={:.4}\thigh={:.4}",
        screen.low, screen.value, screen.high
    );
    (state, screen.value)
}

fn noise() -> window::Fx {
    let mut x = 0x2545_f491_u32;
    Box::new(move |frame: [f32; 2]| {
        frame.map(|v| {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            // およそ -138 dBFS の peak。
            v + ((x >> 8) as f32 / 8_388_608.0 - 1.0) * 1.2e-7
        })
    })
}

/// 歪みの深さが、どの捕りの中でも増え続ける線（48 kHz で 8 秒の間に約 28 dB）。
fn moving() -> window::Fx {
    let mut n = 0_u64;
    Box::new(move |frame: [f32; 2]| {
        n += 1;
        let cubic = 0.001 * 25_f32.powf((n % 384_000) as f32 / 384_000.0);
        frame.map(|x| x - cubic * x * x * x)
    })
}

#[test]
fn a_line_without_distortion_reads_below_the_measurable_limit() {
    let mut wrong = vec![];
    for purpose in [40, 41] {
        let gain: window::Fx = Box::new(|frame: [f32; 2]| frame.map(|x| 0.5 * x));
        for (line, fx) in [
            ("straight", None),
            ("gain", Some(gain)),
            ("noise", Some(noise())),
        ] {
            let (state, value) = run(purpose, line, fx);
            if state != BELOW_FLOOR {
                wrong.push(format!("{purpose} {line}: state {state:?} value {value}"));
            }
        }
    }
    assert!(wrong.is_empty(), "{wrong:?}");
}

#[test]
fn a_line_that_changes_during_the_take_keeps_its_reason() {
    let mut wrong = vec![];
    for purpose in [40, 41] {
        let (state, _) = run(purpose, "moving", Some(moving()));
        // 途中で動く線は、「限界以下」にせず、値の幅（state 2）と「動いた」の理由。
        if state != (2, 1) {
            wrong.push(format!("{purpose}: state {state:?}"));
        }
    }
    for purpose in [40, 41] {
        run(purpose, "soft-cubic", Some(chain(purpose)));
    }
    assert!(wrong.is_empty(), "{wrong:?}");
}
