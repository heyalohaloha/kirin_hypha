// Included by measure_metric_dispatch.rs: the static-curve window and its settling classes.
fn static_window(t: &VerifiedTake) -> Option<(StaticStepReadback, usize)> {
    let rate = t.sealed.sample_rate_hz();
    if !rate.is_multiple_of(100)
        || ![rate as usize, 2 * rate as usize].contains(&t.source().len())
        || t.post.len() != t.source().len()
    {
        return None;
    }
    let quiet = quiet_reference(t, rate)?;
    // -100 dBFS is an observed upper bound here, not a made-up noise trace.
    let state = dynamics::read_static_step(t.source(), &t.post, rate / 100, rate, -100.)?;
    Some((state, t.source().len().checked_sub(quiet)?))
}

#[derive(Clone, Copy)]
pub enum StaticTail {
    Legacy,
    Missing,
    Moving(f64),
}

// AUTO static carrier windows are aligned 1 kHz segments. Do not use
// this for stepped envelopes, history, or frequency-varying measurements.
fn static_gain_tail(pre: &[f32], post: &[f32], frames: usize, rate: f64) -> Option<(f64, f64)> {
    let start = pre.len().checked_sub(frames.checked_mul(2)?)?;
    if pre.len() != post.len() || frames == 0 || frames as f64 * 10. != rate {
        return None;
    }
    let (step_sin, step_cos) = (std::f64::consts::TAU * 1000. / rate).sin_cos();
    let measure = |start: usize| {
        let end = start.checked_add(frames)?;
        let pre = pre.get(start..end)?;
        let post = post.get(start..end)?;
        let (mut sin, mut cos) = (0., 1.);
        let (mut xs, mut xc, mut ys, mut yc, mut energy) = (0., 0., 0., 0., 0.);
        for (&x, &y) in pre.iter().zip(post) {
            let (x, y) = (f64::from(x), f64::from(y));
            if !x.is_finite() || !y.is_finite() {
                return None;
            }
            xs += x * sin;
            xc += x * cos;
            ys += y * sin;
            yc += y * cos;
            energy += x * x;
            (sin, cos) = (
                sin * step_cos + cos * step_sin,
                cos * step_cos - sin * step_sin,
            );
        }
        // Exactly 100 carrier periods. Retain the old fundamental coherence
        // and -100 dBFS RMS lower bound without adding FFTs to the worker.
        let n = frames as f64;
        let input = 2. * (xs * xs + xc * xc) / (n * n);
        let output = 2. * (ys * ys + yc * yc) / (n * n);
        if input < 1.0e-10 || output < 1.0e-10 || energy / n - input > input * 1.0e-8 {
            return None;
        }
        let gain_db = 10. * (output / input).log10();
        gain_db.is_finite().then_some(gain_db)
    };
    let before = measure(start)?;
    let last = measure(start + frames)?;
    Some((last, (last - before).abs()))
}

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd)]
enum StaticClass {
    Settled,
    Near,
    Moving,
}

fn two_window_class(delta: f64) -> Option<StaticClass> {
    if !delta.is_finite() || delta < 0. {
        return None;
    }
    Some(if delta < 0.01 {
        StaticClass::Settled
    } else if delta < 0.05 {
        StaticClass::Near
    } else {
        StaticClass::Moving
    })
}

// Frames this list plays at the level: one second when quiet, two from -15 dBFS up. The program
// takes the same rule, so the two cannot drift apart.
fn auto_static_frames(key: grid::GridKey, fs: f64) -> Option<f64> {
    let level = i16::try_from(key.input_mdbfs / 10).ok()?;
    Some(fs * f64::from(Cell::Static(level).ordinary_level_dwell_seconds()))
}

fn static_readback(
    takes: &[VerifiedTake],
    key: grid::GridKey,
    fs: f64,
    auto: bool,
) -> Option<Reading> {
    if key.bin != 1000 || takes.len() != 3 {
        return None;
    }
    let pre = takes[0].source();
    let input = 10.
        * (2. * pre.iter().map(|v| f64::from(*v).powi(2)).sum::<f64>() / pre.len() as f64).log10();
    if !input.is_finite() || (input - f64::from(key.input_mdbfs) / 1000.).abs() > 0.1 {
        return None;
    }
    let (mut min, mut max) = (f64::INFINITY, f64::NEG_INFINITY);
    let mut settled = true;
    let mut start = None;
    let mut last_tail = None;
    let mut class = StaticClass::Settled;
    let mut largest_delta = 0.0_f64;
    for t in takes {
        let Some((result, offset)) = static_window(t) else {
            return Some(Reading::StaticGap(input, None, StaticTail::Legacy));
        };
        if auto {
            // A loud level saved from the old list kept its one-second waveform;
            // it is not an observation of this plan.
            if Some(t.source().len() as f64) != auto_static_frames(key, fs) {
                return Some(Reading::StaticGap(input, None, StaticTail::Missing));
            }
            let Some((tail, delta)) =
                static_gain_tail(t.source(), &t.post, t.source().len() - offset, fs)
            else {
                return Some(Reading::StaticGap(input, None, StaticTail::Missing));
            };
            last_tail = Some(tail);
            largest_delta = largest_delta.max(delta);
            class = class.max(two_window_class(delta)?);
        }
        if start.is_some_and(|before| before != offset) {
            return None;
        }
        start = Some(offset);
        match result {
            StaticStepReadback::Settled(g) => {
                min = min.min(g.output_rms_dbfs);
                max = max.max(g.output_rms_dbfs);
            }
            StaticStepReadback::Unsettled {
                min_output_dbfs,
                max_output_dbfs,
            } => {
                settled = false;
                min = min.min(min_output_dbfs);
                max = max.max(max_output_dbfs);
            }
        }
    }
    // A local average may agree despite unstable shorter sub-windows.
    // Keep that old within-window evidence; it cannot be promoted to near.
    if !settled || class == StaticClass::Moving {
        return Some(Reading::StaticGap(
            input,
            Some([min, max]),
            last_tail.map_or(StaticTail::Legacy, StaticTail::Moving),
        ));
    }
    let start = start?;
    let x = double(takes[0].source().get(start..)?);
    let y = takes
        .iter()
        .map(|t| double(&t.post[start..]))
        .collect::<Vec<_>>();
    let inputs = [0usize, 1, 2].map(|i| grid::GridTake {
        capture_id: takes[i].id().get().into(),
        recipe_id: takes[i].safety.trial().route.plan.into(),
        pre: &x,
        post: &y[i],
        quiet_post: None,
    });
    let mut point =
        grid::level_frequency_point(grid::GridKey { bin: 100, ..key }, fs, inputs).ok()?;
    // Whether the level had come to rest is judged on the whole take.
    let whole = double(takes[0].source());
    let posts = [0usize, 1, 2].map(|i| double(&takes[i].post));
    grid::judge_gain(
        &mut point,
        [&whole; 3],
        [&posts[0], &posts[1], &posts[2]],
        fs,
    );
    Some(if auto {
        Reading::StaticReady(point, largest_delta, class == StaticClass::Near)
    } else {
        Reading::Grid(point)
    })
}
