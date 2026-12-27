use super::*;

// The first low-level proof is immutable through all subsequent captures.
#[derive(Default, Clone, Copy)]
pub(in super::super) struct MarkerOrigin {
    bins: Option<[Option<usize>; 2]>,
    pub(in super::super) changed: bool,
}
impl MarkerOrigin {
    pub(in super::super) fn reject_unverified_first(&mut self) {
        // The tail protection can still use a measured upper bound, but
        // centre-only or unrelated input never establishes the handoff.
        self.bins = None;
        self.changed = true;
    }
    /// The same path, within 2 ms: tape flutter and the changing crossovers of a
    /// multiband compressor move the winning sample of an unchanged path.
    pub(in super::super) fn check(
        &mut self,
        first: bool,
        peaks: [Option<usize>; 2],
        rate: u32,
    ) -> bool {
        let found = |expected: [Option<usize>; 2]| {
            expected
                .iter()
                .zip(&peaks)
                .all(|(a, b)| a.is_some() == b.is_some())
        };
        let same = |expected: [Option<usize>; 2]| {
            expected.iter().zip(&peaks).all(|pair| match pair {
                (Some(a), Some(b)) => a.abs_diff(*b) as f64 <= same_path_samples(rate),
                (a, b) => a.is_none() && b.is_none(),
            })
        };
        if self.changed {
            return false;
        }
        if peaks[0].is_none() {
            // Nothing came back to compare: not a moved delay.
            (self.bins, self.changed) = (None, true);
            return false;
        }
        match self.bins {
            None if first => self.bins = Some(peaks),
            Some(expected) if !first && same(expected) => (),
            Some(expected) if !first && !found(expected) => {
                (self.bins, self.changed) = (None, true);
            }
            _ => self.changed = true,
        }
        !self.changed
    }
    /// The return was found where it can be compared, and it had moved. Names the
    /// reason only; `changed` alone still decides whether the take stands.
    pub(in super::super) fn delay_moved(&self) -> bool {
        self.changed && self.bins.is_some()
    }
}

#[cfg(test)]
mod tests {
    use super::MarkerOrigin;

    fn proven() -> MarkerOrigin {
        let mut origin = MarkerOrigin::default();
        assert!(origin.check(true, [Some(1_000), Some(1_000)], 48_000));
        origin
    }

    #[test]
    fn only_a_moved_return_is_a_changed_delay() {
        let mut moved = proven();
        assert!(!moved.check(false, [Some(1_480), Some(1_480)], 48_000));
        assert!(moved.changed && moved.delay_moved());
        // What follows does not rename the first reason.
        assert!(!moved.check(false, [None, None], 48_000));
        assert!(moved.delay_moved());
        for lost in [[None, None], [Some(1_000), None]] {
            let mut origin = proven();
            assert!(!origin.check(false, lost, 48_000));
            assert!(origin.changed && !origin.delay_moved(), "{lost:?}");
        }
        let mut unverified = proven();
        unverified.reject_unverified_first();
        assert!(unverified.changed && !unverified.delay_moved());
    }
}
