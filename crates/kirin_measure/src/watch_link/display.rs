use super::*;
use crate::meter_session::{MeterSessionPublication, WatchRead};
use std::path::Path;
use std::time::{Instant, SystemTime};

impl WatchMetadata {
    pub fn bind_live_vu_clock(&self, clock: extern "C" fn() -> u64) {
        self.fast_vu.bind_clock(clock);
    }

    pub fn live_vu_wanted(&self) -> bool {
        self.fast_vu.wanted.load(Ordering::Acquire) != 0
    }

    pub fn publish_live_vu(&self, time: u64, channels: u8, values: [f64; 5]) {
        self.fast_vu.publish(time, channels, values);
    }

    pub fn publish_live_vu_batch(
        &self,
        time: u64,
        channels: u8,
        values: [f64; 5],
        origin: u64,
        points: &[[i32; 5]],
    ) {
        self.fast_vu
            .publish_batch(time, channels, values, origin, points);
    }
}

enum Output {
    #[cfg(test)]
    Render,
    Publish,
}

pub struct LocalWatchDisplay {
    pulse: std::sync::OnceLock<Arc<WatchPulse>>,
    publication: Option<Arc<MeterSessionPublication>>,
    spectrum: Option<Arc<crate::SpectrumRuntime>>,
    pub(super) metadata: Arc<WatchMetadata>,
    channels: usize,
    tracker: Option<Arc<crate::record_take::RecordTakeTracker>>,
    audition_active: Option<Arc<AtomicBool>>,
    signal_word: Option<Arc<crate::SignalStateWord>>,
    pub(super) writer: Mutex<Writer>,
}

impl LocalWatchDisplay {
    pub fn new(
        publication: Option<Arc<MeterSessionPublication>>,
        metadata: Arc<WatchMetadata>,
        channels: usize,
    ) -> Self {
        Self {
            pulse: Default::default(),
            publication,
            spectrum: None,
            metadata,
            channels,
            tracker: None,
            audition_active: None,
            signal_word: None,
            writer: Mutex::default(),
        }
    }

    // A replacement IO worker reuses the previous display and sidecar.
    pub(crate) fn bind_pulse(&self) -> Arc<WatchPulse> {
        let pulse = self
            .pulse
            .get_or_init(|| Arc::new(WatchPulse::new(&self.metadata)));
        pulse.bind_current();
        Arc::clone(pulse)
    }

    pub fn with_capture_tracker(
        mut self,
        tracker: Arc<crate::record_take::RecordTakeTracker>,
    ) -> Self {
        self.tracker = Some(tracker);
        self
    }

    pub fn with_signal_state(mut self, word: Arc<crate::SignalStateWord>) -> Self {
        self.signal_word = Some(word);
        self
    }

    pub fn with_audition(mut self, active: Arc<AtomicBool>) -> Self {
        self.audition_active = Some(active);
        self
    }

    pub fn with_spectrum(mut self, spectrum: Arc<crate::SpectrumRuntime>) -> Self {
        self.spectrum = Some(spectrum);
        self
    }

    // Only invoke from the already admitted local atomic Watch writer, for no other destination.
    #[cfg(test)]
    pub(crate) fn extend(
        &self,
        legacy: String,
        signal: SignalState,
        watch_path: &Path,
        owner: &str,
    ) -> String {
        self.render_or_write(legacy, signal, watch_path, owner, false, Output::Render)
            .expect("Watch render does not write")
    }

    /// The caller is the admitted POST Watch writer, not a role supplied by JSON.
    #[cfg(test)]
    pub(crate) fn extend_post(
        &self,
        legacy: String,
        signal: SignalState,
        watch_path: &Path,
        owner: &str,
    ) -> String {
        self.render_or_write(legacy, signal, watch_path, owner, true, Output::Render)
            .expect("Watch render does not write")
    }
    pub(crate) fn write_watch(
        &self,
        legacy: String,
        signal: SignalState,
        watch_path: &Path,
        owner: &str,
        post: bool,
    ) -> std::io::Result<()> {
        if !self.due((watch_path, owner, post), &legacy, signal, Instant::now()) {
            return Ok(());
        }
        self.render_or_write(legacy, signal, watch_path, owner, post, Output::Publish)
            .map(|_| ())
    }

    fn render_or_write(
        &self,
        legacy: String,
        signal: SignalState,
        watch_path: &Path,
        owner: &str,
        post: bool,
        output: Output,
    ) -> std::io::Result<String> {
        let legacy = desk::bounded_watch_legacy(legacy)?;
        // This lock is private to one Watch writer, never to the capture or meter publication.
        let Ok(mut writer) = self.writer.try_lock() else {
            // Only the admitted writer may replace the file. A second tick
            // must not erase a just-published exact view/ACK with legacy JSON.
            return match output {
                #[cfg(test)]
                Output::Render => Ok(legacy),
                Output::Publish => Err(std::io::ErrorKind::WouldBlock.into()),
            };
        };
        let offline = self
            .tracker
            .as_ref()
            .is_some_and(|t| t.watch_block_is_offline());
        let now = SystemTime::now();
        let source = if signal == SignalState::Active && !offline {
            self.publication
                .as_ref()
                .map_or(WatchRead::Unknown, |p| p.try_watch_observation())
        } else {
            WatchRead::Unknown
        };
        let observation = match &source {
            WatchRead::Known(observation) => Some(*observation),
            _ => None,
        };
        let path_changed = writer
            .snapshot_path
            .as_deref()
            .is_some_and(|path| path != watch_path);
        if path_changed || (!writer.owner.is_empty() && writer.owner != owner) {
            // Same editor/engine can rebind after a restored identity or lease replacement.
            // Neither the prior meter stamp nor staged optional values own this destination.
            writer.meter_clock.retire_observation();
            writer.mix_cache = mix_display::Cache::default();
            self.metadata.retire_format_observations();
        }
        if writer.snapshot_path.as_deref() != Some(watch_path) {
            writer.snapshot_path = Some(watch_path.to_owned());
        }
        let monotonic = Instant::now();
        let meter = writer.meter_clock.read(source, monotonic, now);
        // Reuse the same admitted writer path. OFF does not parse or open any request.
        let target = self
            .metadata
            .reverse_enabled
            .load(Ordering::Acquire)
            .then(|| serde_json::from_str::<request::Target>(&legacy).ok())
            .flatten()
            .filter(|target| {
                target.valid()
                    && target.watch_owner_id == owner
                    && target.host_process_id == crate::current_host_process_id()
            });
        let request = target.as_ref().and_then(|target| {
            self.metadata
                .probe_with_shared_permission(watch_path, &target.instance_id)
        });
        let eligible = target
            .as_ref()
            .filter(|_| request.is_some() && self.metadata.reverse_enabled.load(Ordering::Acquire));
        // The ordinary path reads fresh facts under the same lock order as apply.
        // No metadata or reverse mutex is held across filesystem checks or serialization.
        let audition_active = self
            .audition_active
            .as_ref()
            .is_some_and(|active| active.load(Ordering::Acquire));
        if writer.suppress_pair_view_facts != audition_active {
            // No pre-audition measurement can return at END without a new receipt.
            self.metadata.retire_pair_observations();
        }
        writer.suppress_pair_view_facts = audition_active;
        let format_scope = self.metadata.format_scope.load(Ordering::Acquire);
        let tick = self.metadata.reverse_tick(
            &mut writer,
            eligible,
            request.as_ref().and_then(Option::as_ref),
            offline,
        );
        let reverse_enabled = self.metadata.reverse_enabled.load(Ordering::Acquire);
        let blind_barrier = self.metadata.blind_barrier.load(Ordering::Acquire);
        let row = Arc::clone(&writer.metadata);
        let offer = tick.offer
            && reverse_enabled
            && (!blind_barrier || (tick.metadata_current && row.blind));
        let acks = if offer { tick.acks.as_slice() } else { &[] };
        let opened = row.opened.filter(|v| *v != 0);
        let touched = opened.and(row.touched).filter(|v| *v != 0);
        let mut view = opened.and(row.view).and_then(|view| {
            // A cached request view without its exact receipt is not a publishable pair.
            if let Cause::Request(id) = row.cause {
                if !offer
                    || !tick.owns_origin
                    || !acks.iter().any(|ack| {
                        ack.code == request::Code::Applied && ack.request_id.as_bytes() == id
                    })
                {
                    return None;
                }
            }
            Some((view, row.cause))
        });
        let blind = row.blind || blind_barrier;
        if blind {
            view = None;
        } else if offline {
            // An offline bounce may advance capture. It cannot publish a new remote view.
            view = writer.retained_offline_view(owner, opened, touched, view);
        }
        let mut mix_cache = std::mem::take(&mut writer.mix_cache);
        let measurement = (post && tick.metadata_current)
            .then_some(row.measurement)
            .flatten();
        if post && tick.metadata_current {
            mix_cache.select_measurement(measurement);
        }
        let mix_inputs = observation
            .zip(self.publication.as_deref())
            .zip(meter.as_ref().map(|meter| meter.1));
        let spectrum = (!blind).then_some(self.spectrum.as_deref()).flatten();
        let reference_lu = (measurement == Some(Measurement::TwoMix) && !blind && !offline)
            .then_some(row.reference_lu.as_ref())
            .flatten();
        let valid_reference = mix_cache.select_reference_lu(reference_lu).is_some();
        let reference_compare = reference_lu.and(row.reference_compare.as_ref());
        let valid_compare = mix_cache
            .select_reference_compare(reference_compare)
            .is_some();
        if !valid_reference || !valid_compare {
            mix_cache.clear();
        }
        let carries_spectrum = mix_display::carries_spectrum(measurement, view.map(|v| v.0));
        let slim = writer.desk.slim();
        let mix_display = match (
            measurement.filter(|_| valid_reference),
            mix_inputs,
            spectrum,
            view,
        ) {
            (Some(Measurement::TwoMix), Some(((observation, publication), stamp)), spectrum, _) => {
                // BLIND keeps ordinary 2MIX LEVEL/SPACE, but not FREQ.
                let spectrum = spectrum.filter(|_| !slim);
                mix_cache
                    .read_with_spectrum(publication, observation, stamp, monotonic, spectrum)
                    .map(|cached| cached.only_level(slim))
            }
            (
                Some(Measurement::Track),
                Some(((observation, publication), stamp)),
                Some(runtime),
                Some((page, _)),
            ) if page.is_frequency_spectrum() && !slim => {
                mix_cache.read_track_spectrum(publication, observation, stamp, monotonic, runtime)
            }
            _ => {
                mix_cache.clear();
                None
            }
        };
        let frame = Frame {
            // Keep the existing Windows fresh-metadata rule; never gate a label on its folder.
            name: (!cfg!(windows) || tick.metadata_current)
                .then_some(row.name.as_deref())
                .flatten(),
            mix_display,
            playback_passes: if measurement == Some(Measurement::TwoMix) && !blind && !offline {
                row.playback_passes.as_deref().zip(
                    now.duration_since(SystemTime::UNIX_EPOCH)
                        .ok()
                        .and_then(|duration| u64::try_from(duration.as_millis()).ok()),
                )
            } else {
                None
            },
            measurement: row.measurement,
            channels: self.channels,
            sampled_at_ms: meter.as_ref().map(|m| m.1),
            levels: meter.as_ref().map(|m| m.0.as_slice()),
            facts: meter
                .as_ref()
                .map(|_| writer.meter_clock.facts())
                .unwrap_or_default(),
            opened,
            touched,
            view,
            blind,
        };
        let defer_view = tick.defer_view && reverse_enabled && !blind && !offline;
        let fresh_scope = tick.metadata_current && !offline && matches!(self.channels, 1 | 2);
        // A retained view is navigation only, not permission to replay old observations.
        writer.suppress_optional_view_facts = !fresh_scope || signal == SignalState::Bypassed;
        // The writer knows about a stop before the editor's next stage callback.
        writer.suppress_signal_view_facts = signal != SignalState::Active;
        // Some view facts (e.g. spectrum) have their own source clocks. Suppress
        // only the live facts that were admitted by this meter publication.
        writer.suppress_meter_view_facts = self
            .publication
            .as_ref()
            .is_some_and(|publication| publication.stalled_at(monotonic));
        let append_pre = |wire: &mut String| {
            if slim {
                return;
            }
            if post && !blind && fresh_scope && view.is_some_and(|(v, _)| v.has_meter_detail()) {
                if let Some(((observation, source), stamp)) = mix_inputs {
                    meter_detail::append(wire, &row, source, observation, stamp, monotonic);
                }
            }
            if !post && !blind && fresh_scope && !owner.is_empty() {
                if let Some(((observation, source), stamp)) = mix_inputs {
                    meter_pre_space::append(wire, source, observation, stamp, monotonic);
                }
            }
        };
        let written: std::io::Result<_> = match output {
            #[cfg(test)]
            Output::Render => Ok(writer
                .append_with_reverse(&legacy, owner, &frame, FACETS, (offer, acks), defer_view)
                .map(|mut wire| {
                    append_pre(&mut wire);
                    wire
                })),
            Output::Publish => (|| {
                // Commit the link sequence only after the single atomic publication succeeds.
                let mut next = writer.render_with_reverse(
                    &legacy,
                    owner,
                    &frame,
                    FACETS,
                    (offer, acks),
                    defer_view,
                );
                if let Some(projection) = next.as_mut() {
                    append_pre(&mut projection.wire);
                }
                // Blind can arrive after this tick took its metadata snapshot.
                // Do not commit a stale extended projection at that boundary.
                let entered_offline = !offline
                    && self
                        .tracker
                        .as_ref()
                        .is_some_and(|t| t.watch_block_is_offline());
                let stopped_or_bypassed = self.signal_word.as_ref().is_some_and(|word| {
                    let current = crate::load_signal_state(word);
                    (current == SignalState::Bypassed && signal != SignalState::Bypassed)
                        || (signal == SignalState::Active && current != SignalState::Active)
                });
                let entered_audition = !writer.suppress_pair_view_facts
                    && self
                        .audition_active
                        .as_ref()
                        .is_some_and(|active| active.load(Ordering::Acquire));
                if entered_offline
                    || stopped_or_bypassed
                    || entered_audition
                    || (!blind && self.metadata.blind_barrier.load(Ordering::Acquire))
                    || ((tick.metadata_current || view.is_some() || offer)
                        && (writer.projection_version.is_none()
                            || writer.projection_version
                                != self.metadata.local_view_edits.stable()))
                    || format_scope != self.metadata.format_scope.load(Ordering::Acquire)
                {
                    next = None;
                }
                let receipt = next
                    .as_mut()
                    .filter(|_| post && !blind && !offline && !audition_active && fresh_scope)
                    .and_then(|projection| {
                        writer.fast_vu.attach_post(
                            &self.metadata,
                            watch_path,
                            owner,
                            signal,
                            &mut projection.wire,
                        )
                    });
                let bytes = next
                    .as_ref()
                    .map_or(legacy.as_bytes(), |value| value.wire.as_bytes());
                let saved = writer.save(&self.metadata, watch_path, bytes, receipt, monotonic);
                writer.fast_vu.maintain(
                    watch_path,
                    owner,
                    &self.metadata,
                    fast_vu::Sources {
                        pulse: self.pulse.get(),
                        signal: self.signal_word.as_ref(),
                        tracker: self.tracker.as_ref(),
                        audition: self.audition_active.as_ref(),
                        v2: fast_vu_v2_contract::V2Scope::from_watch(
                            &legacy, watch_path, owner, post,
                        ),
                        freq: self
                            .spectrum
                            .as_ref()
                            .filter(|_| carries_spectrum && valid_reference && !slim)
                            .map(Arc::downgrade),
                        space: self.publication.as_ref().map(Arc::downgrade),
                    },
                    saved.is_ok()
                        && next.is_some()
                        && !offline
                        && !blind
                        && matches!(self.channels, 1 | 2),
                );
                writer.desk.bind(&writer.fast_vu);
                saved?;
                Ok(next.map(|value| value.commit(&mut writer, owner)))
            })(),
        };
        writer.mix_cache = mix_cache;
        let written = written?;
        let offered = eligible.filter(|_| offer);
        if written.is_some() && !defer_view && writer.last_reverse_offer.as_ref() != offered {
            writer.last_reverse_offer = offered.cloned();
        }
        if written.is_some() && tick.metadata_current && offer {
            if let Some(target) = eligible {
                if let Ok(mut reverse) = self.metadata.reverse.try_lock() {
                    reverse.published_for(target, writer.seq, writer.published_view);
                }
            }
        }
        Ok(written.unwrap_or(legacy))
    }
}
