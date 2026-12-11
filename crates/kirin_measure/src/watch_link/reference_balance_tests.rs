use super::reference_series::SeriesState;
use super::reference_series_wire::{SeriesOffer, SeriesWire};
use super::{BalanceCurveInput, BalanceInput, BalanceLineInput, BalanceRowInput, ReferenceBalance};
use std::time::Instant;

const EXAMPLE: &str = r#"{"version":1,"reference_revision":28,"snapshot_revision":7,"part":0,"parts":1,"total_rows":2,"all":true,"drawing":"all_shape","a":{"centers":null,"medians":null},"rows":[{"id":"preset-a/check-b/candidate-01","name":"見本1.wav","number":1,"target":false,"centers":null,"medians":null,"drawGainDb":null},{"id":"target-01","name":"目標1.wav","number":2,"target":true,"centers":null,"medians":null,"drawGainDb":null}],"lines":[{"id":"target-01","colour":1,"order":0}],"shape":null}"#;

fn row(id: &str, name: &str, number: u8, target: bool) -> BalanceRowInput {
    BalanceRowInput {
        id: id.into(),
        name: Some(name.into()),
        number,
        target,
        curve: BalanceCurveInput::default(),
        gain: f64::NAN,
    }
}
fn fixture() -> BalanceInput {
    BalanceInput {
        snapshot_revision: 7,
        all: true,
        drawing: 3,
        a: BalanceCurveInput::default(),
        rows: vec![
            row("preset-a/check-b/candidate-01", "見本1.wav", 1, false),
            row("target-01", "目標1.wav", 2, true),
        ],
        lines: vec![BalanceLineInput {
            id: "target-01".into(),
            colour: 1,
        }],
        shape: None,
    }
}
fn empty_wire() -> String {
    r#"{"link":{"caps":["mix_display/1"]},"mix_display":{"reference_lu":{"reference_revision":28}}}"#.into()
}
fn offer(source: &SeriesState, now: Instant, max_bytes: usize) -> SeriesOffer<'_> {
    SeriesOffer {
        source,
        revision: Some(28),
        mix_selected: true,
        in_link_from: 0,
        now,
        max_bytes,
    }
}

#[test]
fn exact_balance_synthetic_contract_and_invalid_id() {
    let value = ReferenceBalance::new(28, fixture()).unwrap();
    assert_eq!(value.single.as_deref(), Some(EXAMPLE));
    let mut invalid = fixture();
    invalid.rows[0].id = "a/../private".into();
    assert!(ReferenceBalance::new(28, invalid).is_none());
    let mut invalid = fixture();
    invalid.lines[0].id = "unlisted".into();
    assert!(ReferenceBalance::new(28, invalid).is_none());
}

#[test]
fn multipart_selection_capacity_order_and_same_revision_withdrawal() {
    let mut input = fixture();
    input.rows.clear();
    input.lines.clear();
    for i in 0_u8..6 {
        let mut item = row(&format!("song-{i}"), "曲.wav", i + 1, false);
        item.curve = BalanceCurveInput {
            centers: (20..84).map(f64::from).collect(),
            medians: vec![-20.0; 64],
        };
        input.rows.push(item);
    }
    let now = Instant::now();
    let mut state = SeriesState::default();
    assert!(state.set_balance(ReferenceBalance::new(28, input), Some(28), now));
    let mut writer = SeriesWire::default();
    let mut wire = empty_wire();
    let base = wire.clone();
    writer.append(&mut wire, offer(&state, now, base.len()));
    assert_eq!(wire, base);
    for expected in 0..3 {
        let mut wire = empty_wire();
        writer.append(&mut wire, offer(&state, now, 5200));
        let json: serde_json::Value = serde_json::from_str(&wire).unwrap();
        assert_eq!(
            json["mix_display"]["reference_lu"]["reference_revision"],
            28
        );
        assert_eq!(json["reference_balance"]["part"], expected);
        assert_eq!(json["reference_balance"]["parts"], 3);
        assert_eq!(json["reference_balance"]["total_rows"], 6);
    }
    let mut wire = empty_wire();
    assert!(state.set_balance(None, Some(28), now));
    writer.append(&mut wire, offer(&state, now, 16_384));
    assert!(wire.contains("\"reference_balance\":null"));
    assert!(!state.set_balance(ReferenceBalance::new(28, fixture()), Some(28), now));
}
