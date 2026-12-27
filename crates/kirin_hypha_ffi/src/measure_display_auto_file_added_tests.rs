//! The added frequencies carry the same names as the line saved before them.
use super::*;
use kirin_measure::{
    measure_auto_inventory::session::bundle::file::Bin, measure_presentation::MeasureState as State,
};

fn line(post: Option<f64>, delta: Option<f64>) -> Curve {
    Curve {
        row: None,
        ordinal: 3,
        plan_id: 91,
        trial: 502,
        reference: "H1".into(),
        band: "L".into(),
        unit: "dB".into(),
        delta_unit: delta.map(|_| "dB".into()),
        axis: "Hz",
        basis: "aligned",
        bins: vec![Bin {
            x: 1000.,
            pre: None,
            post,
            delta,
            low: None,
            high: None,
            state: if post.is_some() {
                State::Measured
            } else {
                State::NotMeasured
            },
            reason: String::new(),
        }],
    }
}

#[test]
fn an_added_list_takes_the_names_of_its_line_or_is_refused() {
    let main = line(Some(1.), Some(0.5));
    let mut added = Vec::new();
    push_added(&mut added, &main, line(Some(2.), None)).unwrap();
    assert_eq!(added[0].delta_unit, main.delta_unit);
    let mut other = line(Some(2.), None);
    other.trial = 503;
    assert_eq!(push_added(&mut added, &main, other), None);
    let mut other = line(Some(2.), None);
    other.basis = "raw";
    assert_eq!(push_added(&mut added, &main, other), None);
    assert_eq!(added.len(), 1);
}

#[test]
fn a_list_with_nothing_read_is_left_out() {
    let mut added = Vec::new();
    push_added(&mut added, &line(Some(1.), None), line(None, None)).unwrap();
    assert!(added.is_empty());
}
