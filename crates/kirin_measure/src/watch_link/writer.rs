//! One Watch snapshot: the v2 text unchanged, then the link envelope and the facets that fit.
use super::*;

#[derive(Default)]
pub(super) struct Writer {
    pub(super) metadata: Arc<Metadata>,
    pub(super) owner: String,
    pub(super) seq: u64,
    pub(super) facts: Vec<FacetState>,
    pub(super) last_view: Option<(WatchView, Cause)>,
    pub(super) published_view: Option<(WatchView, u64)>,
    pub(super) last_focus: Option<(u64, Option<u64>)>,
    pub(super) meter_clock: WatchMeterClock,
    pub(super) mix_cache: mix_display::Cache,
    pub(super) blind: bool,
    pub(super) last_reverse_offer: Option<request::Target>,
    pub(super) last_published_acks: Vec<request::Ack>,
    pub(super) projection_version: Option<u64>,
    reference_wire: reference_wire_parts::WireReference,
    reference_series: reference_series_wire::SeriesWire,
}

pub(super) struct WireProjection {
    pub(super) wire: String,
    seq: u64,
    facts: Vec<FacetState>,
    blind: bool,
    reverse: Option<ReverseProjection>,
    reference_wire: reference_wire_parts::WireReference,
    reference_series: reference_series_wire::SeriesWire,
}

struct ReverseProjection {
    published_view: Option<(WatchView, u64)>,
    last_view: Option<(WatchView, Cause)>,
    last_focus: Option<(u64, Option<u64>)>,
    acks: Vec<request::Ack>,
}

impl WireProjection {
    pub(super) fn commit(self, writer: &mut Writer, owner: &str) -> String {
        writer.owner.clear();
        writer.owner.push_str(owner);
        writer.seq = self.seq;
        writer.facts = self.facts;
        writer.blind = self.blind;
        writer.reference_wire = self.reference_wire;
        writer.reference_series = self.reference_series;
        if let Some(reverse) = self.reverse {
            writer.published_view = reverse.published_view;
            writer.last_view = reverse.last_view;
            writer.last_focus = reverse.last_focus;
            writer.last_published_acks = reverse.acks;
        }
        self.wire
    }
}

#[derive(Serialize)]
pub(super) struct Link<'a> {
    pub(super) version: u8,
    pub(super) seq: u64,
    pub(super) caps: Vec<&'static str>,
    pub(super) accepts: &'a [&'static str],
    pub(super) ack: &'a [request::Ack],
    pub(super) hold: Option<&'static str>,
    pub(super) omitted: &'a [&'static str],
}

impl Writer {
    pub(super) fn holds_same_view(&self, target: &request::Target) -> bool {
        self.last_reverse_offer.as_ref() == Some(target)
            && self.metadata.request_owner.as_ref() == Some(target)
            && self.metadata.opened.map(|at| (at, self.metadata.touched)) == self.last_focus
            && self.published_view.is_some_and(|(view, _)| {
                self.metadata.view == Some(view)
                    && self.last_view == Some((view, self.metadata.cause))
                    && matches!(self.metadata.cause, Cause::Request(_))
            })
    }

    pub(super) fn retained_offline_view(
        &self,
        owner: &str,
        opened: Option<u64>,
        touched: Option<u64>,
        current: Option<(WatchView, Cause)>,
    ) -> Option<(WatchView, Cause)> {
        // Retain only identical, confirmed open-window facts. Absence is not an old view.
        if self.owner == owner
            && opened
                .map(|at| (at, touched))
                .is_some_and(|key| self.last_focus == Some(key))
            && self.last_view == current
        {
            self.last_view
        } else {
            None
        }
    }

    #[cfg(test)]
    pub(super) fn append(
        &mut self,
        legacy: &str,
        owner: &str,
        frame: &Frame<'_>,
        facets: &[Registration],
    ) -> Option<String> {
        self.append_with_reverse(legacy, owner, frame, facets, (false, &[]), false)
    }

    #[cfg(test)]
    pub(super) fn append_with_reverse(
        &mut self,
        legacy: &str,
        owner: &str,
        frame: &Frame<'_>,
        facets: &[Registration],
        reverse: (bool, &[request::Ack]),
        defer_view: bool,
    ) -> Option<String> {
        self.render_with_reverse(legacy, owner, frame, facets, reverse, defer_view)
            .map(|next| next.commit(self, owner))
    }

    pub(super) fn render_with_reverse(
        &self,
        legacy: &str,
        owner: &str,
        frame: &Frame<'_>,
        facets: &[Registration],
        (offer, acks): (bool, &[request::Ack]),
        defer_view: bool,
    ) -> Option<WireProjection> {
        let prefix = legacy.strip_suffix('}')?;
        if !prefix.starts_with('{') || prefix.len() <= 1 || prefix.len() >= MAX_WATCH_BYTES {
            return None;
        }
        let reset = self.owner != owner || self.facts.len() != facets.len();
        let defer_view = defer_view && !reset;
        let base_seq = if reset { 0 } else { self.seq };
        let mut next = base_seq;
        let mut facts = if reset {
            vec![FacetState::default(); facets.len()]
        } else {
            self.facts.clone()
        };
        let probes: Vec<_> = facets
            .iter()
            .map(|r| {
                if (r.hidden)(frame) {
                    None
                } else {
                    (r.build)(frame)
                }
            })
            .collect();
        if base_seq == 0
            || self.blind != frame.blind
            || facts
                .iter()
                .zip(&probes)
                .zip(facets)
                .any(|((old, new), r)| {
                    !(defer_view && r.name == "view")
                        && old.semantic.as_ref() != new.as_ref().map(|r| &r.semantic)
                })
        {
            next = base_seq.checked_add(1)?;
        }
        next = next.max(acks.iter().map(|ack| ack.seq).max().unwrap_or(0));
        let mut selected = Vec::new();
        let mut omitted = Vec::new();
        for ((r, state), probe) in facets.iter().zip(&mut facts).zip(probes) {
            if defer_view && r.name == "view" {
                continue; // Withhold the wire facet but leave the last confirmed hash/seq intact.
            }
            let (semantic, body) = match probe {
                Some(probe) => (Some(probe.semantic), Some(probe.body)),
                None => (None, None),
            };
            if state.semantic != semantic {
                state.seq = next;
                state.semantic = semantic;
            }
            if let Some(body) = body {
                match body.render(state.seq) {
                    Some(json) if json.len() <= r.max => selected.push((r.name, json)),
                    _ => omitted.push(r.name),
                }
            }
        }

        let alias = format!(
            ",\"editor_opened_at_ms\":{}",
            serde_json::to_string(&frame.opened).ok()?
        );
        let fit = |alias_len| {
            let mut omitted = omitted.clone();
            let mut count = selected.len();
            let mut facet_bytes: usize = selected
                .iter()
                .map(|(name, json)| name.len() + json.len() + 4)
                .sum();
            loop {
                let link = serde_json::to_string(&Link {
                    version: 1,
                    seq: next,
                    caps: facets.iter().map(|f| f.cap).collect(),
                    accepts: if offer { &["view/1"] } else { &[] },
                    ack: acks,
                    hold: frame.blind.then_some("blind"),
                    omitted: &omitted,
                })
                .ok()?;
                // Leave one byte for the final closing brace.
                if prefix.len() + ",\"link\":".len() + link.len() + alias_len + facet_bytes
                    < MAX_WATCH_BYTES
                {
                    return Some((link, count));
                }
                count = count.checked_sub(1)?;
                let (name, json) = &selected[count];
                facet_bytes -= name.len() + json.len() + 4;
                omitted.push(name);
            }
        };
        // The legacy alias takes priority over optional facets, but not over link/hold.
        let (link, count, alias) = if let Some((link, count)) = fit(alias.len()) {
            (link, count, alias.as_str())
        } else {
            let (link, count) = fit(0)?;
            (link, count, "")
        };
        let mut wire = format!("{prefix},\"link\":{link}{alias}");
        let mut mix_insert_at = None;
        let mut meter_insert_at = None;
        for (name, json) in &selected[..count] {
            if *name == "meter_display" && json.ends_with('}') {
                meter_insert_at = Some((
                    wire.len() + ",\"meter_display\":".len() + json.len() - 1,
                    json.len(),
                ));
            }
            if *name == "mix_display" && json.starts_with('{') && json.len() > 2 {
                mix_insert_at = Some(wire.len() + ",\"mix_display\":{".len());
            }
            wire.push_str(&format!(",\"{name}\":{json}"));
        }
        wire.push('}');
        if let Some((passes, stamp)) = frame.playback_passes {
            let omitted_mix = facets.iter().any(|facet| facet.name == "mix_display")
                && frame.mix_display.is_some()
                && mix_insert_at.is_none();
            playback_passes::add_to_watch(
                &mut wire,
                mix_insert_at,
                omitted_mix,
                next,
                stamp,
                passes,
                MAX_WATCH_BYTES,
            );
        }
        if let Some(((at, meter_bytes), extra)) =
            meter_insert_at.zip(meter_display::surround_extension(frame))
        {
            let meter_limit = facets.iter().find(|r| r.name == "meter_display")?.max;
            if wire.len() + extra.len() <= MAX_WATCH_BYTES
                && meter_bytes + extra.len() <= meter_limit
            {
                wire.insert_str(at, &extra);
            }
        }
        let reference_wire = if reset {
            reference_wire_parts::WireReference::default()
        } else {
            self.reference_wire
        };
        let revision = if frame.blind {
            None
        } else {
            frame
                .mix_display
                .and_then(mix_display::Cached::reference_revision)
        };
        let now = std::time::Instant::now();
        let reference_wire = reference_wire.append(
            &mut wire,
            reference_wire_parts::MetersOffer {
                row: self.metadata.reference_meters.as_deref(),
                revision,
                mix_selected: mix_insert_at.is_some(),
                in_link_from: prefix.len(),
                now,
                max_bytes: MAX_WATCH_BYTES,
            },
        );
        let mut reference_series = if reset {
            reference_series_wire::SeriesWire::default()
        } else {
            self.reference_series.clone()
        };
        reference_series.append(
            &mut wire,
            reference_series_wire::SeriesOffer {
                source: &self.metadata.reference_series,
                revision,
                now,
                mix_selected: mix_insert_at.is_some(),
                in_link_from: prefix.len(),
                max_bytes: MAX_WATCH_BYTES,
            },
        );
        if !frame.blind
            && frame.opened.is_some()
            && frame
                .view
                .is_some_and(|(view, _)| view.is_frequency_delta())
        {
            spectrum_compare::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
            spectrum_marks::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
            spectrum_psb::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
        }
        if !frame.blind
            && frame.opened.is_some()
            && frame
                .view
                .is_some_and(|(view, _)| view.is_frequency_spectrum())
        {
            spectrum_low_peaks::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
        }
        if !frame.blind
            && frame.opened.is_some()
            && frame
                .view
                .is_some_and(|(view, _)| view.is_time_or_level_pair())
        {
            time_pair_proof::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
        }
        if !frame.blind
            && frame.opened.is_some()
            && frame.view.is_some_and(|(view, _)| view.is_run_summary())
        {
            meter_run_summary::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
        }
        if !frame.blind && frame.opened.is_some() {
            if let Some((view, _)) = frame.view {
                time_sharp::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES, view);
                if view.is_sharp_needle() {
                    meter_pre_needle::append(&mut wire, &self.metadata, now, MAX_WATCH_BYTES);
                }
            }
        }
        let reverse = (!defer_view).then(|| ReverseProjection {
            published_view: if selected[..count].iter().any(|(name, _)| *name == "view") {
                frame
                    .view
                    .zip(
                        facets
                            .iter()
                            .position(|r| r.name == "view")
                            .and_then(|pos| facts.get(pos))
                            .map(|state| state.seq),
                    )
                    .map(|((view, _), seq)| (view, seq))
            } else {
                None
            },
            last_view: frame.view,
            last_focus: frame.opened.map(|opened| (opened, frame.touched)),
            acks: acks.to_vec(),
        });
        Some(WireProjection {
            wire,
            seq: next,
            facts,
            blind: frame.blind,
            reverse,
            reference_wire,
            reference_series,
        })
    }
}

#[cfg(test)]
#[test]
fn watch_unselected_name_candidate_never_advances_the_published_meter_sequence() {
    let legacy = r#"{"v":2}"#;
    let owner = "synthetic-owner";
    let hidden = Frame {
        playback_passes: None,
        mix_display: None,
        name: None,
        measurement: None,
        channels: 2,
        sampled_at_ms: None,
        levels: None,
        surround_5_1: None,
        opened: None,
        touched: None,
        view: None,
        blind: false,
    };
    let named = Frame {
        name: Some("Synthetic Vocal"),
        ..hidden
    };
    let mut writer = Writer::default();
    let project = |state: &Writer, frame: &Frame<'_>| {
        state
            .render_with_reverse(legacy, owner, frame, FACETS, (false, &[]), false)
            .unwrap()
    };

    project(&writer, &hidden).commit(&mut writer, owner);
    let anonymous_seq = writer.seq;
    let refused = project(&writer, &named);
    let published = project(&writer, &hidden).commit(&mut writer, owner);
    assert!(refused.wire.contains("Synthetic Vocal"));
    assert!(published.contains(r#""track_name":null"#));
    assert_eq!(writer.seq, anonymous_seq);

    assert!(project(&writer, &named)
        .commit(&mut writer, owner)
        .contains("Synthetic Vocal"));
    assert_eq!(writer.seq, anonymous_seq + 1);
    assert!(project(&writer, &hidden)
        .commit(&mut writer, owner)
        .contains(r#""track_name":null"#));
    assert_eq!(writer.seq, anonymous_seq + 2);
}

#[cfg(test)]
#[test]
fn watch_selected_privacy_projection_preserves_deferred_view_receipt() {
    let legacy = r#"{"v":2}"#;
    let owner = "synthetic-owner";
    let id = *b"40100102-1234-4abc-8def-123456789011";
    let view = WatchView::from_codes(2, 3, 1, 2).unwrap();
    let ack = request::Ack {
        request_id: std::str::from_utf8(&id).unwrap().to_owned(),
        code: request::Code::Applied,
        seq: 1,
    };
    let hidden = Frame {
        name: None,
        playback_passes: None,
        mix_display: None,
        measurement: None,
        channels: 2,
        sampled_at_ms: None,
        levels: None,
        surround_5_1: None,
        opened: Some(1),
        touched: Some(2),
        view: Some((view, Cause::Request(id))),
        blind: false,
    };
    let named = Frame {
        name: Some("Synthetic Vocal"),
        ..hidden
    };
    let mut writer = Writer::default();
    writer
        .append_with_reverse(
            legacy,
            owner,
            &hidden,
            FACETS,
            (true, std::slice::from_ref(&ack)),
            false,
        )
        .unwrap();
    let published = writer.published_view;
    assert_eq!(published, Some((view, 1)));
    let offered_seq = writer.seq;
    let deferred = |writer: &Writer, frame: &Frame<'_>| {
        writer
            .render_with_reverse(legacy, owner, frame, FACETS, (false, &[]), true)
            .unwrap()
    };
    let _discarded_name = deferred(&writer, &named);
    let wire: serde_json::Value =
        serde_json::from_str(&deferred(&writer, &hidden).commit(&mut writer, owner)).unwrap();
    assert!(wire.get("view").is_none());
    assert_eq!(wire["link"]["ack"], serde_json::json!([]));
    assert!(wire["meter_display"]["track_name"].is_null());
    assert_eq!(writer.seq, offered_seq);
    assert_eq!(writer.published_view, published);
    assert_eq!(writer.last_view, Some((view, Cause::Request(id))));
    assert_eq!(writer.last_focus, Some((1, Some(2))));
    assert_eq!(writer.last_published_acks, vec![ack]);
}
