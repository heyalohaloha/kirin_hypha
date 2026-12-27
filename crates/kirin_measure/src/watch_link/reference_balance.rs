//! Read-only Balance view: reject incomplete input; transmit one immutable snapshot.
use super::{reference_balance_encoding as encode, reference_meters::MAX_REFERENCE_REVISION};
use serde::Serialize;

const BANDS: usize = 64;
const MAX_PART_BYTES: usize = 12_288;

#[derive(Default)]
pub struct BalanceCurveInput {
    pub centers: Vec<f64>,
    pub medians: Vec<f32>,
}

pub struct BalanceRowInput {
    pub id: String,
    pub name: Option<String>,
    pub number: u8,
    pub target: bool,
    pub curve: BalanceCurveInput,
    pub gain: f64,
}

pub struct BalanceLineInput {
    pub id: String,
    pub colour: u8,
}

pub struct BalanceShapeInput {
    pub centers: Vec<f64>,
    pub mean: Vec<f32>,
    pub low: Vec<f32>,
    pub high: Vec<f32>,
    pub count: u8,
    pub unmatched: bool,
}

pub struct BalanceInput {
    pub snapshot_revision: u64,
    pub all: bool,
    pub drawing: u8,
    pub a: BalanceCurveInput,
    pub rows: Vec<BalanceRowInput>,
    pub lines: Vec<BalanceLineInput>,
    pub shape: Option<BalanceShapeInput>,
}

#[derive(Serialize, Default)]
struct Curve {
    centers: Option<String>,
    medians: Option<String>,
}

impl Curve {
    fn from_input(input: &BalanceCurveInput) -> Option<Self> {
        match (input.centers.len(), input.medians.len()) {
            (0, 0) => Some(Self::default()),
            (BANDS, BANDS) => Some(Self {
                centers: Some(encode::centers(&input.centers)?),
                medians: Some(encode::values(&input.medians, -300.0, 120.0)?),
            }),
            _ => None,
        }
    }
}

#[derive(Serialize)]
struct Row {
    id: String,
    name: Option<String>,
    number: u8,
    target: bool,
    #[serde(flatten)]
    curve: Curve,
    #[serde(rename = "drawGainDb")]
    gain: Option<f64>,
}

#[derive(PartialEq, Eq, Serialize)]
struct Line {
    id: String,
    colour: u8,
    order: u8,
}

#[derive(Serialize)]
struct Shape {
    centers: String,
    mean: String,
    low: String,
    high: String,
    count: u8,
    unmatched: bool,
}

impl Shape {
    fn from_input(shape: &BalanceShapeInput, total: usize) -> Option<Self> {
        if shape.count == 0
            || usize::from(shape.count) > total
            || [
                shape.centers.len(),
                shape.mean.len(),
                shape.low.len(),
                shape.high.len(),
            ] != [BANDS; 4]
            || shape
                .mean
                .iter()
                .zip(&shape.low)
                .zip(&shape.high)
                .any(|((&m, &l), &h)| !(m.is_nan() && l.is_nan() && h.is_nan() || l <= m && m <= h))
        {
            return None;
        }
        Some(Self {
            centers: encode::centers(&shape.centers)?,
            mean: encode::values(&shape.mean, -300.0, 120.0)?,
            low: encode::values(&shape.low, -300.0, 120.0)?,
            high: encode::values(&shape.high, -300.0, 120.0)?,
            count: shape.count,
            unmatched: shape.unmatched,
        })
    }
}

#[derive(Serialize)]
struct Part<'a> {
    version: u8,
    reference_revision: u64,
    snapshot_revision: u64,
    part: usize,
    parts: usize,
    total_rows: usize,
    all: bool,
    drawing: &'static str,
    a: Option<&'a Curve>,
    rows: &'a [Row],
    lines: Vec<&'a Line>,
    shape: Option<&'a Shape>,
}

#[derive(PartialEq, Eq)]
pub(super) struct BalanceKey {
    all: bool,
    drawing: &'static str,
    rows: Vec<(String, bool)>,
    lines: Vec<Line>,
}

pub struct ReferenceBalance {
    pub(super) reference_revision: u64,
    pub(super) snapshot_revision: u64,
    pub(super) key: BalanceKey,
    pub(super) single: Option<String>,
    pub(super) split: Vec<String>,
}

fn revision(value: u64) -> bool {
    (1..=MAX_REFERENCE_REVISION).contains(&value)
}

fn safe_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 500
        && id
            .bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"._:-/".contains(&c))
        && !id
            .split('/')
            .any(|piece| piece.is_empty() || piece == ".." || piece == ".")
        && !(id.as_bytes().get(1) == Some(&b':') && id.as_bytes().get(2) == Some(&b'/'))
}

fn display_name(name: String) -> Option<String> {
    (!name.trim().is_empty()
        && name.len() <= 96
        && name != "."
        && name != ".."
        && !name
            .chars()
            .any(|c| c.is_control() || matches!(c, '/' | '\\'))) // a basename, never a path
    .then_some(name)
}

impl ReferenceBalance {
    pub fn new(reference_revision: u64, input: BalanceInput) -> Option<Self> {
        if !revision(reference_revision)
            || !revision(input.snapshot_revision)
            || input.rows.len() > 32
            || input.lines.len() > 32
        {
            return None;
        }
        let drawing = match input.drawing {
            1 => "lines",
            2 => "shape",
            3 => "all_shape",
            _ => return None,
        };
        let a = Curve::from_input(&input.a)?;
        let mut rows = Vec::<Row>::with_capacity(input.rows.len());
        let mut targets = 0;
        for (i, row) in input.rows.into_iter().enumerate() {
            if usize::from(row.number) != i + 1
                || !safe_id(&row.id)
                || rows.iter().any(|r| r.id == row.id)
                || (!row.target && targets != 0)
            {
                return None;
            }
            targets += usize::from(row.target);
            rows.push(Row {
                id: row.id,
                name: row.name.and_then(display_name),
                number: row.number,
                target: row.target,
                curve: Curve::from_input(&row.curve)?,
                gain: encode::scalar(row.gain, -120.0, 120.0)?,
            });
        }
        if targets > 16 || rows.len() - targets > 16 {
            return None;
        }
        let mut lines = Vec::<Line>::with_capacity(input.lines.len());
        for (order, line) in input.lines.into_iter().enumerate() {
            if line.colour > 63
                || !rows.iter().any(|row| row.id == line.id)
                || lines.iter().any(|r| r.id == line.id)
            {
                return None;
            }
            lines.push(Line {
                id: line.id,
                colour: line.colour,
                order: order as u8,
            });
        }
        let shape = if let Some(shape) = input.shape {
            if !input.all || input.drawing == 1 {
                return None;
            }
            Some(Shape::from_input(&shape, rows.len())?)
        } else {
            None
        };
        let piece = |part: usize, parts: usize, subset: &[Row], first: bool| {
            let value = Part {
                version: 1,
                reference_revision,
                snapshot_revision: input.snapshot_revision,
                part,
                parts,
                total_rows: rows.len(),
                all: input.all,
                drawing,
                a: first.then_some(&a),
                rows: subset,
                lines: lines
                    .iter()
                    .filter(|l| subset.iter().any(|r| r.id == l.id))
                    .collect(),
                shape: if first { shape.as_ref() } else { None },
            };
            let json = serde_json::to_string(&value).ok()?;
            (json.len() <= MAX_PART_BYTES).then_some(json)
        };
        let single = piece(0, 1, &rows, true);
        let parts = rows.len().div_ceil(4) + 1;
        let mut split = Vec::with_capacity(parts);
        split.push(piece(0, parts, &[], true)?);
        for (i, subset) in rows.chunks(4).enumerate() {
            split.push(piece(i + 1, parts, subset, false)?);
        }
        let key = BalanceKey {
            all: input.all,
            drawing,
            rows: rows.into_iter().map(|r| (r.id, r.target)).collect(),
            lines,
        };
        Some(Self {
            reference_revision,
            snapshot_revision: input.snapshot_revision,
            key,
            single,
            split,
        })
    }
}
