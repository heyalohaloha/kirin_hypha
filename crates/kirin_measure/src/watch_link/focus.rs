use super::{Facet, FacetBody, Frame};
use serde::Serialize;

#[derive(Serialize)]
pub(super) struct Wire {
    version: u8,
    pub(super) seq: u64,
    opened_at_ms: Option<u64>,
    touched_at_ms: Option<u64>,
}

pub(super) fn facet<'a>(frame: &Frame<'a>) -> Option<Facet<'a>> {
    Facet::new(
        (frame.opened, frame.touched),
        FacetBody::Focus(Wire {
            version: 1,
            seq: 0,
            opened_at_ms: frame.opened,
            touched_at_ms: frame.touched,
        }),
    )
}
