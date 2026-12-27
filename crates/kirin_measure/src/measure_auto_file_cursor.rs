// Included by measure_auto_file.rs: what is new since the last copy, and the still-moving tail text.
// Backward-compatible unavailable reason. The named value is an observation
// of the last 100 ms, not a steady gain and not a completed ordinal.
const MOVING_TAIL_PREFIX: &str = "STILL MOVING; last 100 ms gain ";

pub fn moving_tail_reason(db: f64) -> Option<String> {
    db.is_finite()
        .then(|| format!("{MOVING_TAIL_PREFIX}{db:+.6} dB"))
}

fn moving_tail_db(reason: &str) -> Option<f64> {
    let db = reason
        .strip_prefix(MOVING_TAIL_PREFIX)?
        .strip_suffix(" dB")?
        .parse::<f64>()
        .ok()?;
    (moving_tail_reason(db)?.as_str() == reason).then_some(db)
}

#[derive(Clone, Default)]
pub struct Cursor {
    through: usize,
    planned: usize,
}

impl Cursor {
    pub fn collect(&mut self, session: &AutoSession) -> Option<Part> {
        if session.cursor <= self.through || session.queue.len() > 16384 {
            return None;
        }
        let start = u32::try_from(self.through + 1).ok()?;
        // A resumed group can discard previously planned refinements. Copy
        // from the surviving planned prefix; the Journal must validate the rewind.
        let planned = self.planned.min(session.queue.len());
        let copy = Part {
            context: session.context.clone(),
            first: self.through,
            planned,
            added: session.queue.get(planned..)?.to_vec(),
            completed: session
                .completed
                .range(start..)
                .map(|(&i, v)| (i, v.clone()))
                .collect(),
            unavailable: session
                .unavailable
                .range(start..)
                .map(|(&i, v)| (i, v.clone()))
                .collect(),
            finished: session.state == Advance::Complete,
            derived: Vec::new(),
            trial_run: 0,
        };
        self.through = session.cursor;
        self.planned = session.queue.len();
        Some(copy)
    }
}

fn write_moving_tail(
    csv: &mut String,
    identity: &str,
    ordinal: u32,
    plan: &str,
    receipt: u64,
    reason: &str,
) -> Option<()> {
    // An old unavailable reason or a malformed number has no extra row.
    if let Some(db) = moving_tail_db(reason) {
        // A value written as zero has one spelling: never "-0.000000".
        let db = if db.abs() < 5e-7 { 0.0 } else { db };
        write!(
            csv,
            "{identity},{ordinal},{plan},,,,{receipt},,not_measured,tail_gain_100ms,dB,{db:+.6},,still_moving"
        )
        .ok()?;
        csv.push_str(",,,,,,,,,,");
        write_csv_reason (csv, reason)?;
    }
    Some(())
}

#[cfg(test)]
mod moving_tail_csv_tests {
    use super::*;

    #[test]
    fn ordinary_csv_tail_is_a_named_observation_not_a_steady_value() {
        let value = moving_tail_reason(-1.2345678).unwrap();
        assert_eq!(value, "STILL MOVING; last 100 ms gain -1.234568 dB");
        let mut csv = String::new();
        write_moving_tail(&mut csv, "identity", 18, "1234", 5678, &value).unwrap();
        let fields = csv.trim_end().split(',').collect::<Vec<_>>();
        assert_eq!(fields.len(), 25);
        assert_eq!(fields[24], value);
        assert_eq!(fields[6], "5678");
        assert_eq!(fields[7], "");
        assert_eq!(
            &fields[8..12],
            &["not_measured", "tail_gain_100ms", "dB", "-1.234568"]
        );
        assert_eq!(fields[13], "still_moving");
    }

    #[test]
    fn old_unavailable_and_nonfinite_values_are_not_observations() {
        for reason in [
            "UNSETTLED",
            "NO QUIET REFERENCE",
            "NO USABLE TAIL",
            "STILL MOVING; last 100 ms gain NaN dB",
            "STILL MOVING; last 100 ms gain -6.0 dB",
        ] {
            let mut csv = String::new();
            write_moving_tail(&mut csv, "identity", 18, "1234", 5678, reason).unwrap();
            assert!(csv.is_empty());
        }
        assert!(moving_tail_reason(f64::INFINITY).is_none());
    }
}
