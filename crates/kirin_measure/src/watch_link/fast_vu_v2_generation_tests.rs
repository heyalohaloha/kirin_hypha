use super::*;

#[test]
fn new_render_generation_waits_for_its_own_observation() {
    let p = place(false);
    let o = owner(&p);
    let slot = LargeSlot::default();
    let mut w = V2Writer::default();
    slot.publish(Some(&checkpoints(1, 0, 48_000, 16_384, 2)));
    shown(&slot, 1, T0, 9, 9 * 48);
    tick(&mut w, Some(&o), &p, &slot, 10, T0);
    assert_eq!(o.v2().unwrap().1["generation"], 1);

    // Seek repeats the absolute sample coordinates before prior proof has expired.
    let restart = T0 + 14 * MS;
    slot.publish(Some(&LiveVuCheckpoints {
        callback_ns: restart,
        ..checkpoints(2, 0, 48_000, 16_384, 2)
    }));
    shown(&slot, 1, T0, 15, 500); // a late prior observation, not the new block
    tick(&mut w, Some(&o), &p, &slot, 16, restart);
    assert!(o.v2().is_none());
    shown(&slot, 2, restart, 17, 300);
    tick(&mut w, Some(&o), &p, &slot, 18, restart);
    let packet = o.v2().unwrap().1;
    assert_eq!(packet["generation"], 2);
    assert_eq!(packet["seq"], 2);
    assert_eq!(o.v1(), V1);
}
