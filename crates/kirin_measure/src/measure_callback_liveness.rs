use super::LivenessEvaluator;

impl LivenessEvaluator {
    /// Only a native fixture before the first audio callback may bind this clock.
    #[cfg(feature = "test-support")]
    pub fn bind_native_test_clock(&self, clock: extern "C" fn() -> u64) -> bool {
        self.before_first_callback() && self.native_test_clock.set(clock).is_ok()
    }

    /// 製品 reader 用: 内部 `epoch` で now を取り、heartbeat を観測して鮮度を返す。
    pub fn is_live(&self) -> bool {
        #[cfg(feature = "test-support")]
        if let Some(test_clock) = self.native_test_clock.get() {
            return self.is_live_at(test_clock());
        }
        self.is_live_at(self.epoch.elapsed().as_nanos() as u64)
    }
}

/// B-115: POST pair 変更ロックの述語。**実再生中（playing）かつ live**（processBlock 進行中）の
/// ときだけロックする。playing が凍結値でも live=false ならロックしない（false-release 防止 /
/// G-115-248「実再生中は lock 維持・processing 停止中は解除」の精緻化。SignalState とは別軸＝
/// B-107 で無音再生中も state=Inactive になるため state を live の代用にしない）。
#[inline]
pub fn pair_lock_active(playing: bool, live: bool) -> bool {
    playing && live
}
