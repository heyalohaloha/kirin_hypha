//! The burst reading through plain paths and a compressor, at every usual rate.
use super::*;
use kirin_measure::measure_purpose_plan::burst::TimeBurstPlan;

/// Gaussian noise of the given rms, the same every run.
pub(crate) fn noisy(x: &[f64], rms: f64) -> Vec<f64> {
    let mut state = 0x2545_f491_u64;
    let mut next = || {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        ((state >> 11) as f64 + 0.5) / (1_u64 << 53) as f64
    };
    x.iter()
        .map(|v| {
            let (a, b) = (next(), next());
            v + rms * (-2. * a.ln()).sqrt() * (std::f64::consts::TAU * b).cos()
        })
        .collect()
}

/// Peak detector, 4:1 above -24 dBFS, attack 10 ms, release 100 ms.
pub(crate) fn compressed(x: &[f64], rate: u32) -> Vec<f64> {
    let k = |seconds: f64| (-1. / (seconds * f64::from(rate))).exp();
    let (attack, release) = (k(0.010), k(0.100));
    let mut level = 0.0_f64;
    x.iter()
        .map(|&v| {
            let a = v.abs();
            level = a + (if a > level { attack } else { release }) * (level - a);
            let over = 20. * level.max(1e-9).log10() + 24.;
            v * 10_f64.powf(-over.max(0.) * 0.75 / 20.)
        })
        .collect()
}

#[test]
fn a_plain_path_gives_a_burst_without_overshoot_at_every_rate() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let quiet = std::num::NonZeroU32::new(rate / 10).unwrap();
        let plan = TimeBurstPlan::prepare(rate, -12., -12., quiet, quiet).unwrap();
        let reference: Vec<f64> = plan
            .render_offline()
            .iter()
            .map(|&v| f64::from(v as f32))
            .collect();
        let w = plan.windows();
        let (edge, end) = (w.tone_body.start as usize, w.plateau.end as usize);
        let hold = rate.div_ceil(1000) as usize;
        let written = time::impulse_response(&reference, f64::from(rate), hold)
            .unwrap()
            .envelope;
        let read = |post: Vec<f64>| {
            burst_response(
                &post,
                &written,
                rate,
                (edge / 2)..(edge - edge / 4),
                (end - 3 * hold)..(end - hold),
                w.plateau.start as usize..end,
                edge..end,
            )
        };
        for (name, post) in [
            ("none", reference.clone()),
            ("gain", reference.iter().map(|v| 0.501 * v).collect()),
            ("noise", noisy(&reference, 0.001)),
        ] {
            let found = read(post).unwrap_or_else(|| panic!("{rate} {name}: not read"));
            println!(
                "{rate} burst {name} overshoot {:.4}",
                found.overshoot_percent
            );
            assert!(found.overshoot_percent < 0.05, "{rate} {name}");
            assert!(found.settling_seconds.is_some(), "{rate} {name}");
        }
        // A compressor this slow keeps turning down through the 10 ms burst,
        // so it has no plateau and must not be given one.
        assert!(read(compressed(&reference, rate)).is_none(), "{rate}");
        // A real overshoot is still read.
        let mut peaked = reference.clone();
        for v in &mut peaked[edge..edge + 3 * hold] {
            *v *= 1.5;
        }
        let found = read(peaked).unwrap().overshoot_percent;
        println!("{rate} burst peaked overshoot {found:.1}");
        assert!((30.0..60.0).contains(&found), "{rate} {found}");
    }
}

#[test]
fn a_step_reads_no_overshoot_on_plain_paths_at_every_rate() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let edge = rate as usize / 2;
        let window = rate.div_ceil(20) as usize;
        let level = f64::from(10_f64.powf(-12. / 20.) as f32);
        let step: Vec<f64> = (0..rate as usize)
            .map(|n| if n < edge { 0. } else { level })
            .collect();
        let read = |post: Vec<f64>| {
            step_response(
                &post[edge - window..edge],
                &post[post.len() - window..],
                post[edge..].to_vec(),
                rate,
            )
        };
        for (name, post) in [
            ("none", step.clone()),
            ("gain", step.iter().map(|v| 0.501 * v).collect()),
            ("noise", noisy(&step, 0.001)),
        ] {
            let Some(Ok(found)) = read(post) else {
                panic!("{rate} {name}: not read")
            };
            println!(
                "{rate} step {name} overshoot {:.4}",
                found.overshoot_percent
            );
            assert!(found.overshoot_percent < 0.05, "{rate} {name}");
            assert!(found.settling_seconds.is_some(), "{rate} {name}");
        }
        let Some(Ok(found)) = read(compressed(&step, rate)) else {
            panic!("{rate} compressed: not read")
        };
        println!(
            "{rate} step compressed overshoot {:.1}",
            found.overshoot_percent
        );
        assert!(found.overshoot_percent > 20., "{rate}");
    }
}
