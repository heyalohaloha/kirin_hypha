use super::read_local_json;

/// Files saved before the value was withheld still open with their number.
pub(super) fn assert_older_number_is_still_read(saved: &[u8]) {
    let mut legacy: serde_json::Value = serde_json::from_slice(saved).unwrap();
    legacy["results"][0]["value"] = serde_json::json!(-2.7);
    let bytes = serde_json::to_vec(&legacy).unwrap();
    let read = read_local_json(bytes.as_slice()).unwrap();
    assert_eq!(read.results[0].value, Some(-2.7));
}
