use super::number;

#[test]
fn auto_csv_number_formats_decimal_without_a_group_separator() {
    assert_eq!(number(Some(-23.75)), "-23.75");
    assert_eq!(number(Some(0.125)), "0.125");
    assert_eq!(number(Some(0.0)), "0");
    assert_eq!(number(None), "");
    let row = format!(
        "{},{},{}\r\n",
        number(Some(-23.75)),
        number(None),
        number(Some(0.125))
    );
    let vals: Vec<_> = row.trim_end_matches("\r\n").split(',').collect();
    assert_eq!(vals.len(), 3);
    assert_eq!(vals[0].parse::<f64>().unwrap(), -23.75);
    assert_eq!(vals[1], "");
    assert_eq!(vals[2].parse::<f64>().unwrap(), 0.125);
    assert!("-23,75".parse::<f64>().is_err());
}
