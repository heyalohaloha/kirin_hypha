//! Fixed Watch receipt window: a still-visible request view keeps its exact applied receipt.
use super::{Ack, Code};
use std::collections::VecDeque;

const ACKS: usize = 4;

#[derive(Default)]
pub(super) struct AckWindow {
    rows: VecDeque<Ack>,
    origin: Option<[u8; 36]>,
}
impl AckWindow {
    pub(super) fn set_origin(&mut self, origin: Option<[u8; 36]>) {
        self.origin = origin;
    }

    pub(super) fn push(&mut self, ack: Ack) {
        if self.rows.len() == ACKS {
            let oldest_other = self.rows.iter().position(|row| {
                row.code != Code::Applied
                    || self
                        .origin
                        .as_ref()
                        .is_none_or(|id| row.request_id.as_bytes() != id)
            });
            let Some(index) = oldest_other else { return };
            self.rows.remove(index);
        }
        self.rows.push_back(ack);
    }

    pub(super) fn iter(&self) -> impl Iterator<Item = &Ack> {
        self.rows.iter()
    }
}
