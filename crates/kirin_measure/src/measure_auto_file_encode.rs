pub(super) fn encode(
    s: Snapshot<'_>,
    name: &str,
    when: u64,
    reports: &BTreeMap<u32, Receipt>,
    curves: &[&Curve],
    added: &[&Curve],
) -> Option<Export> {
    if curves
        .iter()
        .chain(added)
        .flat_map(|c| &c.bins)
        .any(|b| !b.proof_consistent())
    {
        return None;
    }
    let states = (1..=s.plan.len() as u32)
        .map(|i| {
            if let Some(o) = s.completed.get(&i) {
                o.history
                    .as_ref()
                    .map(|h| h.state)
                    .or_else(|| {
                        reports
                            .get(&i)
                            .and_then(|r| r.metrics.first())
                            .map(|m| m.state)
                    })
                    .unwrap_or_else(|| {
                        // The load item owns no take: it reads the processing time
                        // of an earlier one, which it cites as evidence.
                        let load = o.recipe.cell == Cell::Single(super::super::Family::Cpu);
                        let sourced = if load {
                            !o.evidence.is_empty()
                        } else {
                            !o.receipts.is_empty()
                        };
                        if sourced && !o.values.is_empty() && o.values.iter().all(|v| v.is_finite())
                        {
                            State::Measured
                        } else {
                            State::NotMeasured
                        }
                    })
            } else if s.unavailable.get(&i).is_some_and(|r| r == "DELAY UNSTABLE") {
                State::DelayUnstable
            } else {
                State::NotMeasured
            }
        })
        .collect();
    // The original context still governs pair/receipt equality. Only the
    // serialized copy has the OS display label; CSV and PNG SHA use those bytes.
    let mut os_context = (*s.context).clone();
    let label = crate::measure_export::os_daw_label(&os_context.host);
    if label != os_context.host.as_str() {
        os_context.host = label.to_owned();
    }
    let product = Product {
        capture: Snapshot {
            context: &os_context,
            ..s
        },
        measured_at_unix_ms: Id::new(when).map(Id::get),
        pair_name: crate::measure_export::share_visible_label(name),
        condition_name: "AUTO",
        judgment: None,
        reports,
        states,
        curves,
        added: added_save::AddedBlock { added_curves: added },
    };
    let json = serde_json::to_vec(&product).ok()?;
    if json.len() > MAX_LOCAL_JSON_BYTES {
        return None;
    }
    let s = &product.capture;
    let png_identity = format!(
        "hypha.auto.v2:{}:{}:{:x}",
        s.context.hypha_version,
        s.context.run,
        Sha256::digest(&json)
    );
    let identity = text(&png_identity);
    // User labels live in JSON only. Text fields are fixed codes and sentences, quoted by `text`.
    let mut csv = String::from(concat!(
        "identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,",
        "value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz,reason\r\n"
    ));
    if !s.context.resumed_runs.is_empty() {
        let n = s.context.resumed_runs.len();
        write!(
            csv,
            "{identity},0,,,,,,,control,resumed_runs,count,{n},,,,,,,,,,,,,\r\n"
        )
        .ok()?;
    }
    if let Some(end) = s.end {
        write!(
            csv,
            "{identity},{},,,,,,,control,{},s,{},,,,,,,,,,,,,\r\n",
            end.item,
            text(&format!("end_cause_{}", end.code)),
            end.seconds
        )
        .ok()?;
        end.write_widest(&mut csv, &identity)?;
    }
    for (i, state) in product.states.iter().enumerate() {
        let k = i as u32 + 1;
        let Some(o) = s.completed.get(&k) else {
            let plan = reports
                .get(&k)
                .map(|r| r.plan_id.to_string())
                .unwrap_or_default();
            let range = reports.get(&k).and_then(|r| {
                s.unavailable
                    .get(&k)
                    .and_then(|reason| unsettled_range(r, reason))
            });
            if let Some([low, high]) = range {
                write!(
                    csv,
                    "{identity},{k},{plan},,,,,,{},unsettled_input_range,dBFS,,,unsettled,,,,,,{low},{high},,,",
                    text(word(*state))
                )
                .ok()?;
            } else {
                write!(
                    csv,
                    "{identity},{k},{plan},,,,,,{},,,,,,,,,,,,,,,",
                    text(word(*state))
                )
                .ok()?;
            }
            write_csv_reason(
                &mut csv,
                s.unavailable
                    .get(&k)
                    .map(String::as_str)
                    .unwrap_or_default(),
            )?;
            // Preserve the existing not_measured row and the empty metrics
            // of unavailable reports. The CSV adds a distinct observation.
            if let (Some(reason), Some(report)) = (s.unavailable.get(&k), reports.get(&k)) {
                if report.kind == 18 && report.qualifier == 3 {
                    write_moving_tail(&mut csv, &identity, k, &plan, report.last_take, reason)?;
                }
            }
            continue;
        };
        let p = &o.recipe;
        let lead = format!(
            "{identity},{k},{},{},{}",
            p.plan, p.actual_hz, p.level_cdbfs
        );
        let code = text(word(*state));
        if p.cell == Cell::Single(super::super::Family::Cpu) {
            for ((metric, unit), v) in [
                ("median", "ms"),
                ("p99", "ms"),
                ("median_budget", "percent"),
                ("p99_budget", "percent"),
                ("observations", "count"),
            ]
            .into_iter()
            .zip(&o.values)
            {
                write!(
                    csv,
                    "{lead},,,,{code},{},{},{v},,raw,,,,,,,,,,,\r\n",
                    text(metric),
                    text(unit)
                )
                .ok()?;
            }
        } else {
            let noise = p.cell == Cell::Single(super::super::Family::NoiseFloor);
            let zero_bound = noise
                && reports
                    .get(&k)
                    .is_some_and(|r| r.kind == 29 && r.qualifier == 3);
            let basis = if zero_bound {
                "BELOW -144.49 dBFS (measurement limit)"
            } else if matches!(
                p.cell,
                Cell::Single(super::super::Family::Safety | super::super::Family::Sync)
            ) || noise
            {
                "raw"
            } else {
                "aligned"
            };
            for (j, (id, v)) in o.receipts.iter().zip(&o.values).enumerate() {
                let gain = number((!noise).then_some(*v));
                let (metric, unit) = if noise {
                    ("quiet", "dBFS")
                } else {
                    ("capture_gain", "dB")
                };
                let observed = number((!zero_bound).then_some(*v));
                let capture_code = if zero_bound { "below_floor" } else { &code };
                write!(
                    csv,
                    "{lead},{},{id},{gain},{},{},{},{observed},,{},,,,,,,,,,,\r\n",
                    j + 1,
                    text(capture_code),
                    text(metric),
                    text(unit),
                    text(basis)
                )
                .ok()?;
            }
        }
        if let Some(r) = reports.get(&k) {
            if r.limited_floor {
                write!(
                    csv,
                    "{lead},,,,verified_digital_zero,control,,,,,,,,,,,,,,,\r\n"
                )
                .ok()?;
            }
            for m in &r.metrics {
                // HISTORY は値を持たず、大きい音の前後の差だけを delta の列へ出す。
                let history_delta =
                    if r.kind == 15 && m.name == "history" && m.state == State::History {
                        match o.history.as_ref().and_then(|h| h.evidence.as_ref()) {
                            Some(crate::measure_export::PlotEvidence::History {
                                after_silence,
                                after_loud,
                            }) => Some(after_loud - after_silence),
                            _ => None,
                        }
                    } else {
                        None
                    };
                write!(
                    csv,
                    "{lead},,,,{},{},{},{},{},{},,,,,{},{},{},,{},,\r\n",
                    text(word(m.state)),
                    text(m.name),
                    text(m.unit),
                    number(m.value),
                    number(m.spread),
                    text(m.basis),
                    number(history_delta),
                    number(m.range.map(|v| v[0])),
                    number(m.range.map(|v| v[1])),
                    history_delta.map(|_| "dB").unwrap_or_default()
                )
                .ok()?;
            }
        }
    }
    for (i, c) in curves.iter().enumerate() {
        write_plot_row(&mut csv, &identity, "plot", i + 1, c)?;
        if csv.len() > MAX_LOCAL_JSON_BYTES {
            return None;
        }
    }
    let mut csv = channels::append_channels(&csv, s, curves);
    // Last, after every other row and curve, so nothing before them moves.
    added_save::append_csv(&mut csv, &identity, s, added)?;
    if csv.len() > MAX_LOCAL_JSON_BYTES {
        return None;
    }
    Some(Export {
        json,
        csv,
        png_identity: ("Hypha-Result", png_identity),
    })
}
