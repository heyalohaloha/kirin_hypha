//! Optional C-page facts; the Watch may display these only with the same RLU revision.
use serde::Serialize;

#[derive(Clone, Copy, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
enum Scope {
    Cue,
    Song,
}

#[derive(Clone, Copy, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
enum Level {
    Matched,
    Original,
}

#[derive(Clone, PartialEq, Serialize)]
struct Sides<T> {
    a: T,
    c: T,
}

type Triplet = Option<[f64; 3]>;
#[derive(Clone, PartialEq, Serialize)]
struct Facts {
    crest: Sides<Triplet>,
    loudness_s: Sides<Triplet>,
    width: Sides<Triplet>,
    correlation: Sides<Triplet>,
    attack: Sides<Triplet>,
}

#[derive(Clone, PartialEq, Serialize)]
pub struct ReferenceCompare {
    pub(super) reference_revision: u64,
    scope: Scope,
    a_seconds: Option<f64>,
    level: Level,
    balance_db: [Option<f64>; 4],
    #[serde(skip_serializing_if = "Option::is_none")]
    facts: Option<Facts>,
    #[serde(skip_serializing_if = "Option::is_none")]
    contrast_db: Option<Sides<Option<f64>>>,
}

impl ReferenceCompare {
    /// Cached CUE details must not remain visible under SONG or the opposite
    /// level basis, even if a producer incorrectly reuses its revision.
    pub(super) fn same_projection(&self, other: &Self) -> bool {
        self.reference_revision == other.reference_revision
            && self.scope == other.scope
            && self.level == other.level
    }

    pub fn new(revision: u64, scope: u8, level: u8, values: &[f64; 37]) -> Option<Self> {
        if !(1..=9_007_199_254_740_991).contains(&revision) {
            return None;
        }
        let scope = match scope {
            1 => Scope::Cue,
            2 => Scope::Song,
            _ => return None,
        };
        let level = match level {
            1 => Level::Matched,
            2 => Level::Original,
            _ => return None,
        };
        let finite = |n: f64| n.is_finite().then_some(n);
        let triplet = |i: usize, lo: f64, hi: f64| {
            let a = [values[i], values[i + 1], values[i + 2]];
            (a.iter().all(|n| n.is_finite() && (lo..=hi).contains(n))
                && a[0] <= a[1]
                && a[1] <= a[2])
                .then_some(a)
        };
        let sides = |i, lo, hi| Sides {
            a: triplet(i, lo, hi),
            c: triplet(i + 3, lo, hi),
        };
        let balance = std::array::from_fn(|i| finite(values[i + 1]));
        let facts = (scope == Scope::Cue).then(|| Facts {
            crest: sides(5, f64::MIN, f64::MAX),
            loudness_s: sides(11, f64::MIN, f64::MAX),
            width: sides(17, 0.0, 150.0),
            correlation: sides(23, -1.0, 1.0),
            attack: sides(29, f64::MIN, f64::MAX),
        });
        let contrast = (scope == Scope::Cue).then(|| Sides {
            a: finite(values[35]),
            c: finite(values[36]),
        });
        let has_facts = facts.as_ref().is_some_and(|f| {
            [&f.crest, &f.loudness_s, &f.width, &f.correlation, &f.attack]
                .iter()
                .any(|s| s.a.is_some() || s.c.is_some())
        });
        if !balance.iter().any(Option::is_some)
            && !has_facts
            && contrast
                .as_ref()
                .is_none_or(|c| c.a.is_none() && c.c.is_none())
        {
            return None;
        }
        Some(Self {
            reference_revision: revision,
            scope,
            a_seconds: finite(values[0]).filter(|n| *n > 0.0),
            level,
            balance_db: balance,
            facts,
            contrast_db: contrast,
        })
    }
}
