// Non-RT worker loop in the fast-vu sidecar module.
/// macOS may stretch a default thread's 4 ms wait to 50 ms (timer coalescing). With a
/// 2048-sample host block that lost every sixth callback of the needle people watch.
/// This worker only: never the audio thread, no realtime policy, no process-wide timer.
#[cfg(target_os = "macos")]
fn follow_visible_timing() {
    // SAFETY: changes the calling thread only; a refusal keeps its default class.
    unsafe {
        libc::pthread_set_qos_class_self_np(libc::qos_class_t::QOS_CLASS_USER_INITIATED, 0);
    }
}
#[cfg(not(target_os = "macos"))]
fn follow_visible_timing() {}

/// The needle goes over the bus. This worker only looks whether FREQ or SPACE is asked for.
const FIGURE_LOOK: Duration = Duration::from_millis(100);
/// Nobody shows Hypha.
const QUIET_LOOK: Duration = Duration::from_millis(250);

fn run(
    shared: Arc<Shared>,
    meta: Arc<WatchMetadata>,
    signal: Arc<crate::SignalStateWord>,
    tracker: Arc<crate::record_take::RecordTakeTracker>,
    audition: Option<Arc<AtomicBool>>,
    pulse: Option<Arc<super::WatchPulse>>,
) {
    follow_visible_timing();
    let mut last_state = None;
    let mut retired = false;
    let mut ahead = 0.0;
    let mut written: Option<(PathBuf, u64, u64)> = None;
    let mut written_source_ns = 0;
    let mut written_channels = 0;
    let mut held = hold::Hold::default();
    let mut late_timer = false;
    let mut first_ring = FirstNeedleRing::default();
    // Removes its own .vu2.json whenever this worker ends, including by unwinding.
    let mut large = v2::V2Writer::default();
    // The newest needle seen while the bus carries it: the 49 points stay beside a live one.
    let mut on_bus = 0;
    let mut freq = fast_freq::Writer::default();
    let mut space = fast_space::Writer::default();
    let mut trace = VuQaTrace::open(shared.token);
    while !shared.closed.load(SeqCst) {
        let lap = Instant::now();
        let mut wrote_short = false;
        let stamp = || -> u64 { meta.fast_vu.clock.get().map_or(0, |read| read()) };
        let traced = trace.as_ref().is_some_and(|t| t.remaining != 0);
        let lap_ns = if traced { stamp() } else { 0 };
        let route = shared.route.lock().ok().and_then(|binding| binding.clone());
        let way = route
            .as_ref()
            .and_then(|r| r.demand.as_ref())
            .map_or(NeedleRoute::File, Demand::needle);
        // FREQ and SPACE keep their files. The needle has one only for an older reader.
        let figures = route.as_ref().filter(|_| way != NeedleRoute::Quiet);
        let binding = figures.filter(|_| way == NeedleRoute::File);
        // A stop has no new VU wire. Notify the sole POST owner independently
        // of the live-sample gate, including when retiring the old file.
        let state = crate::load_signal_state(&signal);
        let closed_tap = state == crate::SignalState::Inactive
            && binding.is_some_and(|r| meta.fast_vu.closed_after(r.after_seq));
        if binding.is_some() && (last_state != Some(state) || (closed_tap && !retired)) {
            if let Some(p) = &pulse {
                p.state_changed();
            }
        }
        last_state = binding.map(|_| state);
        if binding.is_none() {
            first_ring = FirstNeedleRing::default();
        }
        retired = closed_tap;
        let allowed = || {
            !shared.closed.load(SeqCst)
                && meta.fast_vu.wanted.load(SeqCst) == shared.token
                && safe_mode(
                    crate::load_signal_state(&signal),
                    tracker.watch_block_is_offline(),
                    meta.blind_barrier.load(SeqCst),
                    audition.as_ref().is_some_and(|flag| flag.load(SeqCst)),
                )
        };
        // One route, permission, format and channel fence for both the v1 and v2 files.
        let still_bound = |r: &Route| {
            shared.route.lock().is_ok_and(|current| {
                current.as_ref().is_some_and(|current| {
                    current.path == r.path
                        && current.format == r.format
                        && current.after_seq == r.after_seq
                        && current.fresh(Instant::now())
                })
            }) && allowed()
                && r.format == meta.format_scope.load(SeqCst)
                && meta.fast_vu.channels.load(SeqCst) != 0
        };
        let before = meta.fast_vu.seq.load(SeqCst);
        let read = |r: &Route| {
            read_at_most_twice_after_writer_overlap(
                || meta.fast_vu.seq.load(SeqCst),
                || {
                    (r.fresh(Instant::now())
                        && r.format == meta.format_scope.load(SeqCst)
                        && allowed()
                        && r.live_lease())
                    .then(|| meta.fast_vu.read(r, SystemTime::now()))
                    .flatten()
                },
            )
        };
        let next = binding.and_then(|r| read(r).map(|wire| (r, wire)));
        // The 49 points of a long callback belong to a needle somebody asked for.
        let asked = |r: &&Route| r.demand.as_ref().is_none_or(Demand::needle_wanted);
        let long = figures
            .filter(|_| way == NeedleRoute::Bus && meta.fast_vu.large.in_use())
            .filter(asked);
        on_bus = long.map_or(0, |r| read(r).map_or(on_bus, |wire| wire.source_ns));
        let long = long.filter(|_| {
            let age = meta.fast_vu.age_of(on_bus);
            on_bus != 0 && age.is_some_and(|age| age < hold::HOLD_LIMIT)
        });
        // A moment's lateness keeps the file; a closed or changed route removes it now.
        let format = written.as_ref().map_or(0, |(_, format, _)| *format);
        let settled = hold::Lap {
            vu: &meta.fast_vu,
            binding,
            format_scope: meta.format_scope.load(SeqCst),
            before,
            now: Instant::now(),
            source_ns: written_source_ns,
            channels: written_channels,
        }
        .settle(
            &mut written,
            next.as_ref().map(|(route, _)| route.path.as_path()),
            allowed,
            Route::live_lease,
        );
        if let (Some(t), Some(end)) = (trace.as_mut(), held.note(settled)) {
            t.hold(format, end);
        }
        if written.is_none() {
            written_source_ns = 0;
        }
        // A file only left in place is not a new sample: it does not quicken the lap.
        let live_sample = next.is_some() || settled.keep();
        let newest_ns = next.as_ref().map_or(0, |(_, wire)| wire.source_ns);
        if let Some((r, wire)) = next {
            ahead = wire.ahead_seconds;
            if !same_written(written.as_ref(), r, wire.seq) {
                // The first needle of a file is an edge for its readers. Every later
                // sample rides on the ordinary 100 ms POST; the needle has its own file.
                let first = written.is_none();
                let rang = first && first_ring.due(lap);
                if let Some(p) = pulse.as_ref().filter(|_| rang) {
                    p.state_changed();
                }
                let current =
                    || still_bound(r) && meta.fast_vu.sample_age(wire.source_ns).is_some();
                // The sample came from a live lease above. Avoid touching its file twice
                // before encoding; the final guarded rename still requires a live lease.
                let publish = || current() && r.live_lease();
                let seen = if traced { stamp() } else { 0 };
                let mut begin = 0;
                let mut times = FileTimes::default();
                let mut encode_ns = 0;
                let result = if !current() {
                    Err("eligibility_changed")
                } else if let Some(bytes) = {
                    if traced {
                        encode_ns = stamp();
                    }
                    encode_v1_with_optional_batch(&wire)
                } {
                    if traced {
                        begin = stamp();
                    }
                    times.commit(
                        &r.path,
                        &bytes,
                        publish,
                        || if traced { stamp() } else { 0 },
                    )
                } else {
                    Err("encoding_unavailable")
                };
                let sent = result.is_ok();
                if let (Some(trace), Err(why)) = (trace.as_mut().filter(|_| traced), result) {
                    trace.skipped(&wire, r.format, why);
                }
                if sent {
                    // Interior points belong to one block only, so those are never skipped.
                    wrote_short = wire.batch.is_none();
                    written = Some((r.path.clone(), r.format, wire.seq));
                    written_source_ns = wire.source_ns;
                    written_channels = wire.channels;
                    // A write that recovered between two rings still is an edge.
                    if let Some(p) = pulse.as_ref().filter(|_| first && !rang) {
                        p.state_changed();
                    }
                    first_ring = FirstNeedleRing::default();
                }
                let end = times.published;
                if let Some(t) = trace.as_mut().filter(|_| traced && begin != 0 && end != 0) {
                    t.row(
                        &wire,
                        VuQaTiming {
                            format: r.format,
                            seen,
                            begin,
                            end,
                            sent,
                            lap_ns,
                            encode_ns,
                            times,
                        },
                    );
                }
            }
        }
        // v2 exists only beside this worker's own v1 file for the current route, or beside
        // the needle on the bus while long callbacks need the 49 points.
        // A file only left in place does not count: the 49-point file leaves as before.
        let beside = binding.filter(|r| {
            live_sample
                && written.as_ref().is_some_and(|(path, format, seq)| {
                    *path == r.path
                        && *format == r.format
                        && written_belongs_to_binding(*seq, r.after_seq)
                })
        });
        let v1_route = beside.or(long);
        large.sync(
            v1_route.and_then(|r| {
                let facts = r.v2.as_ref()?;
                Some(v2::V2Route {
                    marker: &r.lease_marker,
                    owner: r.owner,
                    facts,
                })
            }),
            &meta.fast_vu.large,
            stamp(),
            newest_ns.max(written_source_ns).max(on_bus),
            || unix_ms(SystemTime::now()).unwrap_or(0),
            || v1_route.is_some_and(|r| still_bound(r) && r.live_lease()),
        );
        // The FREQ curve of an open Spectrum, under the same route, lease and gates. It does
        // not need a v1 file: blocks too long for that needle still have a current curve.
        freq.sync(
            figures.and_then(|r| {
                Some(fast_freq::Target {
                    marker: &r.lease_marker,
                    owner: r.owner,
                    source: r.freq.as_ref()?,
                })
            }),
            Instant::now(),
            SystemTime::now(),
            || figures.is_some_and(still_bound),
            || figures.is_some_and(Route::live_lease),
        );
        // SPACE points, only while Kirin OS asks for them; same route, lease and gates.
        space.sync(
            figures.and_then(|r| {
                Some(fast_space::Target {
                    marker: &r.lease_marker,
                    owner: r.owner,
                    source: r.space.as_ref()?,
                })
            }),
            Instant::now(),
            SystemTime::now(),
            || figures.is_some_and(still_bound),
            || figures.is_some_and(Route::live_lease),
        );
        let rest = wrote_short && !late_timer;
        let wait = match way {
            NeedleRoute::File => {
                dispatch_wait(binding.is_some(), live_sample, rest, ahead, lap.elapsed())
            }
            NeedleRoute::Bus if long.is_some() || freq.live() || space.live() => Some(
                TICK.saturating_sub(lap.elapsed())
                    .max(Duration::from_millis(1)),
            ),
            NeedleRoute::Bus => Some(FIGURE_LOOK),
            NeedleRoute::Quiet => Some(QUIET_LOOK),
        };
        match wait {
            Some(wait) => {
                let asked = Instant::now();
                thread::park_timeout(wait);
                late_timer = woke_late(wait, asked.elapsed());
            }
            None => thread::park(),
        }
    }
    disarm(&meta, shared.token);
    large.withdraw();
    freq.withdraw();
    space.stop();
    if let Some((path, format, _)) = written {
        let _ = std::fs::remove_file(path);
        if let Some(t) = trace.as_mut() {
            t.hold(format, held.close());
        }
    }
}
