//! Readout only; the input transaction and canonical observer cadence stay in engine.rs.
use super::*;

impl MeasureEngine {
    pub(super) fn compute(&self) -> MeasureResult {
        // ── LUFS-M (ITU-R BS.1770-4 Momentary, 400ms sliding) ───────────
        // ebur128 が内部で 400ms ウィンドウを管理する。
        // 未入力部分はゼロとして窓に含まれる。無音の -inf は None にする。
        // B-205: is_finite に加えサブサイレンス・フロアを要求（フロア未満は無信号扱い → None → ---）。
        let raw_momentary = self
            .ebu
            .loudness_momentary_cached()
            .ok()
            .filter(|v| v.is_finite());
        let loudness_supported = metric_rate_supported(self.ebu.rate(), RateMetric::Loudness);
        let lufs_m = raw_momentary
            .filter(|_| loudness_supported)
            .filter(|v| *v > LUFS_VALID_FLOOR_LUFS);
        // B-207 #2: フロア未満（有限だが <= LUFS_VALID_FLOOR）= 残留エネルギーのみの near-silence。
        // この帯では Crest（窓内の比）だけが有限値として残り「LUFS --- / Crest 3.0」の半埋まり行に
        // なるため、行全体を一斉に --- へ収束させる。warmup の -inf（raw=None）は対象外＝Crest は通常表示。
        let momentary_floored = raw_momentary.is_some_and(|v| v <= LUFS_VALID_FLOOR_LUFS);

        // ── True Peak「直近」tp_recent (ITU-R BS.1770-4 Annex 2, 4× oversampling) ──
        // フレーム基準で直近 400ms 以内（LUFS-M と同窓）のエントリのみを最大化する（B-074）。
        // - 通常再生中: LUFS-M と同じ 400ms 窓を実現
        // - 高速/offline bounce: 窓は処理済みフレーム基準なので音声時間と一致（wall-clock 依存なし）
        // - transport 停止 → 再開: reset() が tp_window をクリアし停止前ピークを持ち越さない
        // 有効エントリ 0 件（無音 / reset 直後）は明示的に None（---）を返す。
        let valid_tp: f64 = self
            .tp_window
            .iter()
            .filter(|(_, f)| self.analysis_frames - f < self.tp_window_frames)
            .map(|(v, _)| *v)
            .fold(f64::NEG_INFINITY, f64::max);

        let tp_recent = if true_peak_rate_supported(self.ebu.rate())
            && valid_tp.is_finite()
            && valid_tp > 0.0
        {
            // B-205: dBTP 化後、サブサイレンス・フロア未満は無信号扱い（None → ---）。
            Some(20.0 * valid_tp.log10()).filter(|db| *db > TP_VALID_FLOOR_DBTP)
        } else {
            None // 有効エントリ 0 件（失効済み）または無音 → ---
        };

        // ── True Peak「セッション最大」tp_session_max（正本・Record/.kirin と同一定義）──
        // ebur128 の running max（init=reset 以降）。Watch でも live に見えるよう毎 compute 算出。
        let tp_session_max = self.session_true_peak_dbtp();

        // ── LUFS-S + Crest Factor + PSR ──────────────────────────────────
        // PSR が従来から読んでいた同じ short-term 値を一度だけ取得し、表示経路にも露出する。
        // S もゼロ埋めの未入力部分を含む。サブサイレンス・フロア以下は None。
        let raw_shortterm = self
            .ebu
            .loudness_shortterm_cached()
            .ok()
            .filter(|v| v.is_finite());
        let lufs_s = raw_shortterm
            .filter(|_| loudness_supported)
            .filter(|v| *v > LUFS_VALID_FLOOR_LUFS);

        // B-207 #2: サブサイレンス・フロア帯では Crest も None に倒し、絶対値グリッドの行を
        // 一斉に --- へ収束させる（半埋まり行の回避）。それ以外は通常算出。
        let crest = if momentary_floored {
            None
        } else {
            self.compute_crest()
        };
        // PSR and S own the same complete 3 s window. A quiet M window may
        // not hide a valid earlier peak or short-term loudness.
        let psr = metric_rate_supported(self.ebu.rate(), RateMetric::Psr)
            .then(|| self.psr_window.value(lufs_s))
            .flatten();

        MeasureResult {
            lufs_m: self.meter_gap_ready(4).then_some(lufs_m).flatten(),
            momentary_silence_floor: loudness_supported
                && self.meter_gap_ready(4)
                && momentary_floored
                && self.window_400ms.len() == self.window_400ms_cap,
            // S owns its 3 s window. A quiet final 400 ms can floor M/Crest without erasing
            // valid earlier energy that is still inside the Short-term window.
            lufs_s: self.meter_gap_ready(30).then_some(lufs_s).flatten(),
            computed: true,
            // B-074: `true_peak` フィールドは直近 400ms（tp_recent）の値
            true_peak: self.meter_gap_ready(4).then_some(tp_recent).flatten(),
            tp_session_max,
            crest: self.meter_gap_ready(4).then_some(crest).flatten(),
            psr: self.meter_gap_ready(30).then_some(psr).flatten(),
            ..Default::default()
        }
    }

    /// Crest only: unchanged 400 ms sample peak minus RMS.
    fn compute_crest(&self) -> Option<f64> {
        if self.window_400ms.is_empty() {
            return None;
        }
        let peak = self
            .window_400ms
            .iter()
            .map(|s| s.abs())
            .fold(0.0_f64, f64::max);
        let sum_sq: f64 = if self.n_channels == 2 {
            if !self.window_400ms.len().is_multiple_of(2) {
                return None;
            }
            self.window_400ms
                .iter()
                .step_by(2)
                .zip(self.window_400ms.iter().skip(1).step_by(2))
                .map(|(l, r)| l * l + r * r)
                .sum()
        } else {
            self.window_400ms.iter().map(|s| s * s).sum()
        };
        let rms = (sum_sq / self.window_400ms.len() as f64).sqrt();

        if peak <= 0.0 || rms <= 0.0 {
            return None;
        }

        let peak_db = 20.0 * peak.log10(); // dBFS
        let rms_db = 20.0 * rms.log10(); // dBFS

        Some(peak_db - rms_db)
    }
}

#[cfg(test)]
mod n1801_stereo_pair_tests {
    use super::*;

    // 音を本来の入口から入れるので、PSR は 3 秒の窓（psr_window）を通る。
    fn last(rate: u32, frames: &[(f64, f64)]) -> (f64, f64) {
        let mut engine = MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap();
        let hop = (rate as usize + 5) / 10;
        let mut out = None;
        for chunk in frames.chunks(hop) {
            let pcm: Vec<f64> = chunk.iter().flat_map(|&(l, r)| [l, r]).collect();
            out = Some(engine.push(&pcm).unwrap());
        }
        let out = out.unwrap();
        (out.crest.unwrap(), out.psr.unwrap())
    }

    #[test]
    fn n1801_all_stereo_channel_pairs_keep_crest_and_psr_bits_when_swapped() {
        for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
            let mut seed = 0_u32;
            let mut sample = |scale: f64| {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                f64::from(((f64::from(seed >> 8) / 16_777_216. - 0.5) * scale) as f32)
            };
            let frames: Vec<_> = (0..rate * 16 / 5)
                .map(|_| (sample(0.2), sample(0.03)))
                .collect();
            let peak = frames
                .iter()
                .fold(0.0_f64, |peak, (l, r)| peak.max(l.abs()).max(r.abs()));
            let gain = 10.0_f64.powf(24.0 / 20.0) / peak;
            for kind in 0..5 {
                let pairs: Vec<(f64, f64)> = frames
                    .iter()
                    .map(|&(l, r)| match kind {
                        0 => (l, r),
                        1 => (
                            f64::from(((l + r) * 0.5) as f32),
                            f64::from(((l - r) * 0.5) as f32),
                        ),
                        2 => (l, 0.0),
                        3 => (0.0, r),
                        _ => (f64::from((l * gain) as f32), f64::from((r * gain) as f32)),
                    })
                    .collect();
                let swapped: Vec<_> = pairs.iter().map(|&(l, r)| (r, l)).collect();
                let a = last(rate, &pairs);
                let b = last(rate, &swapped);
                assert_eq!(
                    a.0.to_bits(),
                    b.0.to_bits(),
                    "crest rate={rate} pair={kind}"
                );
                assert_eq!(a.1.to_bits(), b.1.to_bits(), "psr rate={rate} pair={kind}");
            }
        }
    }

    // 手の計算：1 kHz の正弦波、波の高さ 0.1（-20 dBFS）。True Peak は -20 dBTP。
    // 左右に同じ音なら LUFS-S は -20.0、片側だけなら -23.01（BS.1770 の 1 kHz は補正が打ち消し合う）。
    // PSR = 3 秒の最大 True Peak - LUFS-S なので 0.0 と 3.01。
    #[test]
    fn n1825_psr_of_a_steady_sine_matches_the_hand_calculation() {
        for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
            for (right, expected) in [(1.0, 0.0), (0.0, 3.01)] {
                let frames: Vec<_> = (0..rate * 4)
                    .map(|i| {
                        let t = f64::from(i) / f64::from(rate);
                        let x = 0.1 * (2.0 * std::f64::consts::PI * 1000.0 * t).sin();
                        (x, x * right)
                    })
                    .collect();
                let psr = last(rate, &frames).1;
                assert!(
                    (psr - expected).abs() <= 0.05,
                    "rate={rate} right={right} psr={psr}"
                );
            }
        }
    }
}
