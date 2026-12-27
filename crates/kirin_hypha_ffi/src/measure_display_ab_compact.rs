//! Bounded RESPONSE projection. Keep original positions and extrema, never
//! form a segment across an unavailable frequency.
use super::{KirinMeasureAbPoint, MeasurePlotGeometry, MAX_POINTS};

const LOG_BUCKETS: f64 = 96.0;

#[derive(Clone, Copy)]
struct Bucket {
    bin: u32,
    starts_contiguous: bool,
    first: (f64, f64),
    last: (f64, f64),
    min: (f64, f64),
    max: (f64, f64),
}

impl Bucket {
    fn new(bin: u32, joined: bool, p: (f64, f64)) -> Self {
        Self {
            bin,
            starts_contiguous: joined,
            first: p,
            last: p,
            min: p,
            max: p,
        }
    }

    fn add(&mut self, p: (f64, f64)) {
        if p.1 < self.min.1 {
            self.min = p;
        }
        if p.1 > self.max.1 {
            self.max = p;
        }
        self.last = p;
    }

    fn append(self, out: &mut [KirinMeasureAbPoint; MAX_POINTS], count: &mut usize) -> Option<()> {
        let mut points = [self.first, self.min, self.max, self.last];
        points.sort_unstable_by(|a, b| a.0.total_cmp(&b.0));
        let mut previous = None;
        for (hz, db) in points {
            if previous == Some(hz) {
                continue;
            }
            *out.get_mut(*count)? = KirinMeasureAbPoint {
                hz,
                db,
                join_previous: u32::from(self.starts_contiguous || previous.is_some()),
            };
            *count += 1;
            previous = Some(hz);
        }
        Some(())
    }
}

pub(super) fn write_curve(
    curve: &MeasurePlotGeometry,
    out: &mut [KirinMeasureAbPoint; MAX_POINTS],
) -> Option<usize> {
    let mut segments = curve.ordinary.iter().peekable();
    let mut previous = None;
    let mut bucket: Option<Bucket> = None;
    let mut count = 0;
    let compact = curve.points.len() > MAX_POINTS;
    let min_log = curve.points.first()?.0.ln();
    let width = curve.points.last()?.0.ln() - min_log;
    for &(hz, db) in &curve.points {
        while segments.peek().is_some_and(|s| s[1].0 < hz) {
            segments.next();
        }
        let current = (hz, db);
        let joined =
            previous.is_some_and(|prior| segments.peek().is_some_and(|s| **s == [prior, current]));
        previous = Some(current);
        if !compact {
            *out.get_mut(count)? = KirinMeasureAbPoint {
                hz,
                db,
                join_previous: u32::from(joined),
            };
            count += 1;
            continue;
        }
        // Each bucket is additionally split at missing positions. If all
        // these real disjoint pieces cannot fit, fail instead of reconnecting.
        let bin = if width > 0.0 {
            (((hz.ln() - min_log) / width) * LOG_BUCKETS)
                .floor()
                .clamp(0.0, LOG_BUCKETS - 1.0) as u32
        } else {
            0
        };
        if let Some(open) = bucket.as_mut().filter(|open| joined && open.bin == bin) {
            open.add(current);
        } else {
            if let Some(old) = bucket.take() {
                old.append(out, &mut count)?;
            }
            bucket = Some(Bucket::new(bin, joined, current));
        }
    }
    if let Some(last) = bucket {
        last.append(out, &mut count)?;
    }
    Some(count)
}
