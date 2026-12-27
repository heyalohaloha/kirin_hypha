use std::collections::VecDeque;

/// Score one observation per scheduled display tick. Unobserved ticks are
/// misses, never extra observations replayed after a scheduler delay.
pub(crate) struct PollWindow<const N: usize> {
    recent: VecDeque<bool>,
    last: Option<u32>,
    best: usize,
}

impl<const N: usize> PollWindow<N> {
    pub(crate) fn new() -> Self {
        assert!(N > 0);
        Self {
            recent: VecDeque::with_capacity(N),
            last: None,
            best: 0,
        }
    }

    pub(crate) fn observe(&mut self, tick: u32, shown: bool) {
        if let Some(last) = self.last {
            if tick <= last {
                return;
            }
            let missed = (tick - last - 1) as usize;
            if missed >= N {
                self.recent.clear();
            } else {
                for _ in 0..missed {
                    self.push(false);
                }
            }
        }
        self.push(shown);
        self.last = Some(tick);
        self.best = self.best.max(self.recent.iter().filter(|v| **v).count());
    }

    fn push(&mut self, shown: bool) {
        if self.recent.len() == N {
            self.recent.pop_front();
        }
        self.recent.push_back(shown);
    }

    pub(crate) fn best(&self) -> usize {
        self.best
    }
}

#[test]
fn twenty_real_ticks_can_pass_but_duplicate_observations_cannot() {
    let mut window = PollWindow::<30>::new();
    for i in 1..=30 {
        let shown = i % 3 != 0;
        window.observe(i, shown);
        window.observe(i, true);
    }
    assert_eq!(window.best(), 20);
}

#[test]
fn missed_ticks_split_clusters_that_would_otherwise_pass() {
    let mut window = PollWindow::<30>::new();
    for i in (1..=10).chain(41..=50) {
        window.observe(i, true);
    }
    assert_eq!(window.best(), 10);
}

#[test]
fn only_the_current_window_counts_and_stale_samples_do_not_replace_it() {
    let mut window = PollWindow::<4>::new();
    for (tick, shown) in [(1, true), (2, true), (4, true), (5, false), (6, true)] {
        window.observe(tick, shown);
    }
    window.observe(4, true);
    assert_eq!(window.best(), 3);
}
