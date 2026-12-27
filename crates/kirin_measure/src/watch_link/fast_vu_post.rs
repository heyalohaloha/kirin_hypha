// Supplemental timing on the ordinary POST. The scalar meter's own clock,
// readiness and null-on-stop rules remain independent.
#[derive(serde::Serialize)]
pub(super) struct PostReceipt {
    v: u8,
    pub(super) seq: u64,
    state: &'static str,
    callback_at_ms: u64,
    measured_at_ms: u64,
    #[serde(skip)]
    measured_ns: u64,
    #[serde(skip)]
    callback_ns: u64,
    #[serde(skip)]
    format: u64,
    #[serde(skip)]
    owner: uuid::Uuid,
}

impl WatchMetadata {
    /// Register once before playback. Must be RT-safe and concurrent.
    pub fn bind_live_vu_realtime_clock(&self, clock: extern "C" fn() -> u64) {
        self.fast_vu.bind_realtime_clock(clock);
    }

    /// Only a real inactive callback with explicit host stop authority.
    pub fn publish_live_vu_stop(&self, callback_ns: u64) {
        self.fast_vu.stop(callback_ns);
    }
}

impl LiveVu {
    fn closed_after(&self, after: u64) -> bool {
        let seq = self.seq.load(SeqCst);
        seq > after
            && seq & 1 == 0
            && self.stopped.load(SeqCst)
            && self.channels.load(SeqCst) == 0
            && self.seq.load(SeqCst) == seq
    }

    fn receipt(
        &self,
        route: &Route,
        state: crate::SignalState,
        wall: SystemTime,
    ) -> Option<PostReceipt> {
        let seq = self.seq.load(SeqCst);
        let callback = self.ns.load(SeqCst);
        let measured_ns = self.measured_ns.load(SeqCst);
        let stopped = self.stopped.load(SeqCst);
        let channels = self.channels.load(SeqCst);
        let values = self
            .values
            .each_ref()
            .map(|v| f64::from_bits(v.load(SeqCst)));
        if seq & 1 != 0 || seq <= route.after_seq || seq != self.seq.load(SeqCst) {
            return None;
        }
        let now = self.tap_clock.get()?();
        let project = |ns| {
            let age = Duration::from_nanos(now.checked_sub(ns)?);
            if ns == 0 || age >= MAX_SAMPLE {
                return None;
            }
            unix_ms(wall.checked_sub(age)?)
        };
        if callback > measured_ns {
            return None;
        }
        match state {
            crate::SignalState::Active
                if (1..=2).contains(&channels)
                    && !stopped
                    && values.iter().all(|v| v.is_finite())
                    && (0.0..=1.0).contains(&values[4])
                    && (0..channels as usize).all(|ch| {
                        (0.0..=64.0).contains(&values[ch]) && values[ch + 2].abs() <= 1_000_000.0
                    }) => {}
            // Only the explicit host-stop path is evidence. Neither a generic
            // retirement, nor inactivity, nor a missing callback suffices.
            crate::SignalState::Inactive if stopped && channels == 0 => {}
            _ => return None,
        };
        Some(PostReceipt {
            v: v2::POST_OBSERVATION_VERSION,
            owner: route.owner,
            seq: seq / 2,
            state: state.as_str(),
            callback_at_ms: project(callback)?,
            callback_ns: callback,
            format: route.format,
            measured_at_ms: project(measured_ns)?,
            measured_ns,
        })
    }
}

impl Sidecar {
    pub(super) fn attach_post(
        &self,
        meta: &WatchMetadata,
        path: &Path,
        owner: &str,
        state: crate::SignalState,
        wire: &mut String,
    ) -> Option<PostReceipt> {
        let route = self.shared.route.lock().ok()?.clone()?;
        if !route.fresh(Instant::now())
            || route.format != meta.format_scope.load(SeqCst)
            || route.owner.to_string() != owner
            || route.path.parent()?.parent()? != path.parent()?
            || path.file_name()? != "post.json"
            || meta.fast_vu.wanted.load(SeqCst) != self.shared.token
            || !route.live_lease()
        {
            return None;
        }
        let receipt = meta.fast_vu.receipt(&route, state, SystemTime::now())?;
        let extra = format!(
            ",\"vu_observation\":{}",
            serde_json::to_string(&receipt).ok()?
        );
        if !wire.ends_with('}') || wire.len() + extra.len() > super::MAX_WATCH_BYTES {
            return None;
        }
        wire.insert_str(wire.len() - 1, &extra);
        Some(receipt)
    }

    pub(super) fn write_post(
        &self,
        meta: &WatchMetadata,
        path: &Path,
        bytes: &[u8],
        receipt: PostReceipt,
    ) -> std::io::Result<()> {
        use std::io::Write;
        let log = self
            .post_trace
            .get_or_init(|| VuQaTrace::open_named(self.shared.token, "post").map(Mutex::new));
        let Some(mut trace) = log
            .as_ref()
            .and_then(|lock| lock.try_lock().ok())
            .filter(|t| t.remaining > 0)
        else {
            return crate::atomic_file::write_bytes_atomic(path, bytes);
        };
        let stamp = || meta.fast_vu.tap_clock.get().map_or(0, |read| read());
        let flushed = std::cell::Cell::new(0);
        crate::atomic_file::write_bytes_atomic_if(path, bytes, || {
            flushed.set(stamp());
            true
        })?;
        let published = stamp();
        let flushed = flushed.get();
        let wall = unix_ms(SystemTime::now()).unwrap_or(0);
        if !std::fs::symlink_metadata(&trace.marker).is_ok_and(|m| m.file_type().is_file()) {
            trace.remaining = 0;
        } else if receipt.measured_ns <= flushed && flushed <= published && wall != 0 {
            trace.remaining -= 1;
            // Record what the legacy reader can actually consume, including
            // nulls during warmup and on withdrawal. QA only, after rename.
            let scalar = serde_json::from_slice::<serde_json::Value>(bytes)
                .ok()
                .and_then(|body| body["meter_display"]["sampled_at_ms"].as_u64())
                .unwrap_or(0);
            if writeln!(
                trace.out,
                "post_dispatch_v3\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
                receipt.owner,
                receipt.format,
                receipt.seq,
                receipt.state,
                receipt.measured_at_ms,
                receipt.callback_ns,
                receipt.measured_ns,
                flushed,
                published,
                wall,
                scalar
            )
            .is_err()
            {
                trace.remaining = 0;
            }
        }
        Ok(())
    }
}
