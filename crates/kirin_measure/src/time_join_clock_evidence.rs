//! Opt-in diagnostic only. No identifiers, samples, endpoints or clock values are exported.
#[derive(Clone, Copy, Default)]
pub(crate) struct OriginFacts(pub(crate) u16);

impl OriginFacts {
    pub(crate) fn from_values(
        latencies_known: [bool; 2],
        origins: [Option<i64>; 2],
        starts: [Option<i64>; 2],
        auxiliary_known: [bool; 2],
    ) -> Self {
        let equality = |pair: [Option<i64>; 2]| {
            u16::from(pair[0].is_some())
                | u16::from(pair[1].is_some()) << 1
                | u16::from(pair[0].zip(pair[1]).is_some_and(|(a, b)| a == b)) << 2
        };
        Self(
            u16::from(latencies_known[0])
                | u16::from(latencies_known[1]) << 1
                | equality(origins) << 2
                | equality(starts) << 5
                | u16::from(auxiliary_known[0]) << 8
                | u16::from(auxiliary_known[1]) << 9,
        )
    }
}

#[cfg(test)]
#[test]
fn clocks_report_equality_separately_from_presence_even_at_4096() {
    assert_eq!(
        OriginFacts::from_values([false, false], [None, None], [None, None], [false, false]).0,
        0
    );
    let dense = OriginFacts::from_values(
        [false, false],
        [Some(7), Some(7)],
        [Some(7), Some(7)],
        [true, true],
    );
    let shifted = OriginFacts::from_values(
        [false, false],
        [Some(7), Some(4103)],
        [Some(7), Some(4103)],
        [true, true],
    );
    let compensated = OriginFacts::from_values(
        [true, true],
        [Some(7), Some(4103)],
        [Some(7), Some(4103)],
        [true, true],
    );
    assert_eq!(dense.0 ^ shifted.0, (1 << 4) | (1 << 7));
    assert_eq!(compensated.0 ^ shifted.0, 3);
    assert_ne!(shifted.0, 0, "presence is not an origin or latency proof");
    let missing_post = OriginFacts::from_values(
        [true, false],
        [Some(0), None],
        [Some(0), None],
        [true, false],
    );
    assert_eq!(missing_post.0, (1 << 0) | (1 << 2) | (1 << 5) | (1 << 8));
}
