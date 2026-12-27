//! TIME の点にしない区切り（100 ms に満たない端数）で数えた CLIP の回数を、同じ run の次の点へ
//! 持ち越す。LEVEL は全部の区切りを数えるので、RUN（点の合計）も同じ回数になる。点そのものは
//! 完全な 100 ms のまま増やさない。
use crate::meter_history::METER_HISTORY_CHANNELS;

#[derive(Debug, Default)]
pub(super) struct HeldClips {
    run_id: u64,
    counts: [u32; METER_HISTORY_CHANNELS],
}

impl HeldClips {
    /// 次の点を待っている回数と、その run（読むだけ）。
    pub(super) fn pending(&self) -> Option<(u64, [u32; METER_HISTORY_CHANNELS])> {
        (self.counts != [0; METER_HISTORY_CHANNELS]).then_some((self.run_id, self.counts))
    }

    /// この run で待っている回数を取り出す。
    pub(super) fn take(&mut self, run_id: u64) -> Option<(u64, [u32; METER_HISTORY_CHANNELS])> {
        (self.run_id == run_id).then(|| (run_id, std::mem::take(&mut self.counts)))
    }

    /// 次の区切りが別の run なら、点の無くなる持ち越し分を取り出す。
    pub(super) fn leave(&mut self, run_id: u64) -> Option<(u64, [u32; METER_HISTORY_CHANNELS])> {
        if self.run_id == run_id {
            return None;
        }
        let left = self.pending();
        self.counts = [0; METER_HISTORY_CHANNELS];
        left
    }

    /// この区切りの回数を足す。点にする区切り（`publishes`）なら持ち越し分も合わせて返して空にする。
    /// run が変われば、前の run の残りは次の run へ移さない。
    pub(super) fn settle(
        &mut self,
        run_id: u64,
        publishes: bool,
        counts: [u32; METER_HISTORY_CHANNELS],
    ) -> [u32; METER_HISTORY_CHANNELS] {
        if self.run_id != run_id {
            *self = Self {
                run_id,
                ..Self::default()
            };
        }
        for (held, count) in self.counts.iter_mut().zip(counts) {
            *held = held.saturating_add(count);
        }
        if publishes {
            std::mem::take(&mut self.counts)
        } else {
            [0; METER_HISTORY_CHANNELS]
        }
    }
}
