use super::*;

#[test]
fn watch_context_contract_advertises_capability_without_guessing_a_value() {
    let mut closed = frame();
    closed.opened = None;
    closed.touched = None;
    closed.view = None;
    let wire = Writer::default()
        .append(BASE, OWNER, &closed, FACETS)
        .unwrap();
    let payload = read(&wire);
    let caps = payload["link"]["caps"].as_array().unwrap();
    let view = caps.iter().position(|entry| entry == "view/1").unwrap();
    let focus = caps.iter().position(|entry| entry == "focus/1").unwrap();
    assert_eq!(
        focus,
        view + 2,
        "context is deliberately between view and focus"
    );
    assert_eq!(caps[view + 1], "context/1");
    assert!(payload.get("context").is_none(), "unknown is not 2MIX");
    assert_eq!(payload["link"]["accepts"], json!([]));
    assert_eq!(payload["role"], "POST");
}

#[test]
fn watch_mix_display_has_bounded_lowest_priority_additive_registration() {
    let registered = FACETS.last().unwrap();
    assert_eq!(
        (registered.name, registered.cap, registered.max),
        ("mix_display", "mix_display/1", 3072),
        "the numeric facet is registered after all existing facets"
    );
    let wire = read(
        &Writer::default()
            .append(BASE, OWNER, &frame(), FACETS)
            .unwrap(),
    );
    assert_eq!(
        wire["link"]["caps"].as_array().unwrap().last().unwrap(),
        "mix_display/1"
    );
    assert!(
        wire.get("mix_display").is_none(),
        "cap is not a claim of active values"
    );
}
