// Included by measure_metric_dispatch.rs: the levels one take was read at.
fn measure_level_repeats(t: &VerifiedTake, rate: u32, peak: bool) -> Option<[f64; 4]> {
    // Return no missing-as-zero slot: all four values are observed. For
    // loudness use the integrated gate over the entire four-second body.
    let layout = if t.sealed.channels() == 1 {
        LayoutId::Mono
    } else {
        LayoutId::Stereo
    };
    let sent = if t.sealed.channels() == 1 {
        t.source().to_vec()
    } else {
        t.pre
            .iter()
            .zip(&t.right)
            .flat_map(|(&l, &r)| [l, r])
            .collect()
    };
    let returned = &t.stereo_post;
    let pre = capture_level(rate, layout, &sent).ok()?;
    let post = capture_level(rate, layout, returned).ok()?;
    let pair = if peak {
        [
            pre.capture_true_peak_dbtp?,
            post.capture_true_peak_dbtp?,
            pre.sample_peak_dbfs?,
            post.sample_peak_dbfs?,
        ]
    } else {
        use kirin_measure::measure_probe_level::capture_integrated_level;
        if t.source().len() != rate as usize * 4 || layout != LayoutId::Stereo {
            return None;
        }
        let integrated = capture_integrated_level(rate, layout, &sent)?;
        if (integrated + 20.).abs() >= 0.01 {
            return None;
        }
        [
            integrated,
            capture_integrated_level(rate, layout, returned)?,
            pre.capture_true_peak_dbtp?,
            post.capture_true_peak_dbtp?,
        ]
    };
    pair.iter().all(|n| n.is_finite()).then_some(pair)
}

fn levels(t: &VerifiedTake, rate: u32) -> Option<(ProbeLevel, ProbeLevel)> {
    let layout = if t.sealed.channels() == 1 {
        LayoutId::Mono
    } else {
        LayoutId::Stereo
    };
    let sent = if t.sealed.channels() == 1 {
        t.source().to_vec()
    } else {
        t.pre
            .iter()
            .zip(&t.right)
            .flat_map(|(&l, &r)| [l, r])
            .collect()
    };
    Some((
        capture_level(rate, layout, &sent).ok()?,
        capture_level(rate, layout, &t.stereo_post).ok()?,
    ))
}

// A LEVEL × FREQ grid reports the fundamental gain of each real acquisition.
// Broadband RMS would incorrectly include the contribution of distortion.
// A 1 kHz static step is not a grid reading through the initial attack.
// Use only the last 100 ms (ten 10 ms, whole-cycle windows), after checking
// a disjoint post-tail interval from this capture. An unavailable source is
// not zeroed, and no noise-floor estimate is borrowed from another take.
fn quiet_reference(t: &VerifiedTake, rate: u32) -> Option<usize> {
    let tail = t.sealed.host_span()?;
    let channels = t.sealed.channels();
    let quiet = (rate / 10) as usize;
    let safety = t
        .end
        .checked_add(t.pilot.lag_samples().ceil() as i64)?
        .checked_add(i64::from(rate))?
        .checked_add(quiet as i64)?;
    if tail.end < safety
        || t.plan.interval.end != usize::try_from(t.end.checked_sub(t.first.position)?).ok()?
    {
        return None;
    }
    let pcm = t.sealed.samples()?;
    let start = pcm.len().checked_sub(quiet.checked_mul(channels)?)?;
    if pcm
        .get(start..)?
        .iter()
        .any(|v| !v.is_finite() || v.abs() >= 1e-5)
    {
        return None;
    }
    Some(quiet)
}
