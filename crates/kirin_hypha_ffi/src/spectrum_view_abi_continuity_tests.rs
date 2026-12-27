use super::*;
#[test]
fn failed_poll_preserves_all_outputs_and_legacy_batch_layout() {
    let mut batch = super::super::to_c_spectrum_batch(Default::default());
    batch.count = 5;
    let (mut post, mut delta) = (123, 456);
    assert!(!unsafe {
        kirin_hypha_poll_spectrum_batch_continuous(
            std::ptr::null_mut(),
            &mut batch,
            &mut post,
            &mut delta,
        )
    });
    assert_eq!((batch.count, post, delta), (5, 123, 456));
    assert_eq!(std::mem::size_of::<KirinSpectrumBatch>(), 39_608);
    assert_eq!(std::mem::size_of::<KirinSpectrumView>(), 4_400);
}
#[test]
fn a_join_cannot_borrow_a_newer_post_segments_identity() {
    let mut view = super::super::empty_c_spectrum();
    view.post_has_data = 1;
    for endpoint in [3000, 4800, 9600] {
        view.presentation_end_samples = endpoint;
        assert_eq!(post_identity_for(&view, Some((1600, 9600, 17))), 17);
    }
    view.presentation_end_samples = 4800;
    assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 0);
    assert_eq!(post_identity_for(&view, None), 0);
    view.presentation_end_samples = 12800;
    assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 23);
    view.post_has_data = 0;
    assert_eq!(post_identity_for(&view, Some((6400, 12800, 23))), 0);
}
