//! Detached acceptance rubric for an independently exported DAW WAV.
//! The synthetic tests below admit no real DAW file and invoke no external tool.
//! A production evaluator must bind full original SHA and actual reference receipts.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Metric {
    M,
    S,
    I,
    Lra,
    MaxTp,
}

#[derive(Clone, Copy, Debug, PartialEq)]
struct Witness<'a> {
    source_sha: &'a str,
    run: &'a str,
    native_rate: u32,
    channels: u8,
    file_frames: u64,
    first: u64,
    end: u64,
    complete: bool,
    metric: Metric,
    unit: &'a str,
    value: f64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Verdict {
    Unverified,
    ReferenceDisagreement,
    Outside,
    Within,
}

fn compare(h: Witness<'_>, f: Witness<'_>, e: Witness<'_>, tol: f64) -> Verdict {
    let full = matches!(h.metric, Metric::I | Metric::Lra | Metric::MaxTp);
    let unit = match h.metric {
        Metric::Lra => "LU",
        Metric::MaxTp => "dBTP",
        _ => "LUFS",
    };
    let number_of_frames = match h.metric {
        Metric::M => (u64::from(h.native_rate) * 400).div_ceil(1000),
        Metric::S => u64::from(h.native_rate) * 3,
        _ => h.file_frames,
    };
    let frame_match = h.end.checked_sub(h.first) == Some(number_of_frames)
        && h.end <= h.file_frames
        && (!full || (h.first == 0 && h.end == h.file_frames));
    if h.run.is_empty()
        || h.source_sha.len() != 64
        || !h.source_sha.bytes().all(|x| x.is_ascii_hexdigit())
        || h.native_rate == 0
        || !matches!(h.channels, 1 | 2)
        || !frame_match
        || !tol.is_finite()
        || tol <= 0.0
    {
        return Verdict::Unverified;
    }
    for x in [h, f, e] {
        if !x.complete
            || !x.value.is_finite()
            || x.unit != unit
            || (
                x.source_sha,
                x.run,
                x.native_rate,
                x.channels,
                x.file_frames,
                x.first,
                x.end,
                x.metric,
            ) != (
                h.source_sha,
                h.run,
                h.native_rate,
                h.channels,
                h.file_frames,
                h.first,
                h.end,
                h.metric,
            )
        {
            return Verdict::Unverified;
        }
    }
    let within_tolerance = |a: f64, b: f64| (a - b).abs() <= tol + 1.0e-9;
    if !within_tolerance(f.value, e.value) {
        return Verdict::ReferenceDisagreement;
    }
    if within_tolerance(h.value, f.value) && within_tolerance(h.value, e.value) {
        Verdict::Within
    } else {
        Verdict::Outside
    }
}

#[test]
fn same_original_exact_400ms_only_not_a_summary_m_or_max() {
    let h = Witness {
        source_sha: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
        run: "trial-01",
        native_rate: 48000,
        channels: 2,
        file_frames: 96000,
        first: 48000,
        end: 67200,
        complete: true,
        metric: Metric::M,
        unit: "LUFS",
        value: -23.0,
    };
    assert_eq!(compare(h, h, h, 0.1), Verdict::Within);
    assert_eq!(
        compare(h, Witness { first: 48001, ..h }, h, 0.1),
        Verdict::Unverified
    );
    assert_eq!(
        compare(h, h, Witness { channels: 1, ..h }, 0.1),
        Verdict::Unverified
    );
    assert_eq!(
        compare(
            h,
            Witness {
                metric: Metric::MaxTp,
                ..h
            },
            h,
            0.1
        ),
        Verdict::Unverified
    );
    assert_eq!(
        compare(h, Witness { value: -23.2, ..h }, h, 0.1),
        Verdict::ReferenceDisagreement
    );
    assert_eq!(
        compare(Witness { value: -23.2, ..h }, h, h, 0.1),
        Verdict::Outside
    );
    let i = Witness {
        first: 0,
        end: 96000,
        metric: Metric::I,
        ..h
    };
    assert_eq!(compare(i, i, i, 0.1), Verdict::Within);
    assert_eq!(
        compare(i, i, Witness { end: 48000, ..i }, 0.1),
        Verdict::Unverified
    );
    let lra = Witness {
        metric: Metric::Lra,
        unit: "LU",
        ..i
    };
    let tp = Witness {
        metric: Metric::MaxTp,
        unit: "dBTP",
        ..i
    };
    assert_eq!(compare(lra, lra, lra, 1.0), Verdict::Within);
    assert_eq!(compare(tp, tp, tp, 0.3), Verdict::Within);
    assert_eq!(
        compare(
            tp,
            Witness {
                value: f64::NAN,
                ..tp
            },
            tp,
            0.3
        ),
        Verdict::Unverified
    );
    let s = Witness {
        file_frames: 192000,
        first: 48000,
        end: 192000,
        metric: Metric::S,
        ..h
    };
    assert_eq!(compare(s, s, s, 0.1), Verdict::Within);
}
