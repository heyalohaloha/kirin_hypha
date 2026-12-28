// Optional isolated QA timing. Local monotonic observations never enter the
// Watch wire. Only non-audio workers can open or write a trace.
struct VuQaTiming {
    format: u64,
    seen: u64,
    begin: u64,
    end: u64,
    sent: bool,
    lap_ns: u64,
    encode_ns: u64,
    times: FileTimes,
}

struct VuQaTrace {
    marker: PathBuf,
    out: std::fs::File,
    remaining: u32,
}

impl VuQaTrace {
    fn open(token: u64) -> Option<Self> {
        Self::open_named(token, "sender")
    }
    fn open_named(token: u64, name: &str) -> Option<Self> {
        let root = PathBuf::from(std::env::var_os("KIRIN_HYPHA_QA_VU_TRACE_DIR")?);
        if !root.is_absolute() || !std::fs::symlink_metadata(&root).ok()?.file_type().is_dir() {
            return None;
        }
        let marker = root.join("allow-vu-trace");
        if !std::fs::symlink_metadata(&marker)
            .ok()?
            .file_type()
            .is_file()
        {
            return None;
        }
        let out = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(root.join(format!("{name}-{}-{token}.tsv", std::process::id())))
            .ok()?;
        Some(Self {
            marker,
            out,
            remaining: 4096,
        })
    }

    // Optional QA-only failure attribution, never a timing/commit sample.
    // A guard can reject during atomic IO, so this must not assert a disk error.
    fn skipped(&mut self, wire: &Wire, format: u64, why: &'static str) {
        use std::io::Write;
        if self.remaining == 0 {
            return;
        }
        if !std::fs::symlink_metadata(&self.marker).is_ok_and(|m| m.file_type().is_file()) {
            self.remaining = 0;
            return;
        }
        self.remaining -= 1;
        if writeln!(
            self.out,
            "vu_skip_v1\t{}\t{}\t{}\t{}",
            wire.owner, format, wire.seq, why
        )
        .is_err()
        {
            self.remaining = 0;
        }
    }
    // Why a v1 file left, or how a kept one came back: format, end, laps kept, oldest ms.
    fn hold(&mut self, format: u64, (end, laps, longest): (&'static str, u32, Duration)) {
        use std::io::Write;
        if self.remaining == 0 {
            return;
        }
        if !std::fs::symlink_metadata(&self.marker).is_ok_and(|m| m.file_type().is_file()) {
            self.remaining = 0;
            return;
        }
        self.remaining -= 1;
        let ms = longest.as_millis();
        if writeln!(self.out, "vu_hold_v1\t{format}\t{end}\t{laps}\t{ms}").is_err() {
            self.remaining = 0;
        }
    }
    fn row(&mut self, wire: &Wire, timing: VuQaTiming) {
        let VuQaTiming {
            format,
            seen,
            begin,
            end,
            sent,
            lap_ns,
            encode_ns,
            times,
        } = timing;
        use std::io::Write;
        if self.remaining == 0 {
            return;
        }
        if !std::fs::symlink_metadata(&self.marker).is_ok_and(|m| m.file_type().is_file()) {
            self.remaining = 0;
            return;
        }
        self.remaining -= 1;
        // source_ns is callback origin, not proof of acoustic onset; measured
        // atomic I/O includes temp write, recheck and rename.
        if wire.source_ns == 0 || wire.source_ns > seen || seen > begin || begin > end {
            return; // never write cross-clock or time-reversed intervals
        }
        // Monotonic source and worker observations only: no painted/acoustic onset claim.
        if sent
            && (wire.source_ns..=seen).contains(&wire.measured_ns)
            && (begin..=end).contains(&times.flushed.get())
            && times.unix_ms != 0
            && writeln!(
                self.out,
                "vu_dispatch_v3\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
                wire.owner,
                format,
                wire.seq,
                wire.sampled_at_ms,
                wire.source_ns,
                wire.measured_ns,
                wire.ahead_seconds,
                seen,
                begin,
                times.flushed.get(),
                end,
                times.unix_ms
            )
            .is_err()
        {
            self.remaining = 0;
            return;
        }
        // A source can arrive after the worker's lap started, so do not order those two.
        if lap_ns != 0
            && lap_ns <= seen
            && seen <= encode_ns
            && encode_ns <= begin
            && sent
            && writeln!(
                self.out,
                "vu_stages_v1\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
                wire.owner, format, wire.seq, wire.source_ns, lap_ns, seen, encode_ns, begin, end
            )
            .is_err()
        {
            self.remaining = 0;
            return;
        }
        if writeln!(
            self.out,
            "vu_timing_v1\t{}\t{}\t{}\t{}\t{}\t{}\t{}",
            wire.owner, format, wire.seq, wire.source_ns, seen, begin, end
        )
        .and_then(|()| {
            writeln!(
                self.out,
                "publish_v1\t{}\t{}\t{}\t{}",
                wire.owner,
                format,
                wire.seq,
                if sent { "sent" } else { "not_sent" }
            )
        })
        .is_err()
        {
            self.remaining = 0;
        }
    }
}
