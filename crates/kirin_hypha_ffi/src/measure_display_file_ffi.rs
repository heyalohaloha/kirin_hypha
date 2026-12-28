//! U31: one confirmed *local* file write for the currently accepted POST result.
use super::{KirinMeasureDisplayOwner, MeasureTicket, RunState, SelectedExportError};
use kirin_measure::{
    measure_export::ExportError, measure_result_owner::adapter::PrepareExportError,
};
use std::{ffi::c_void, io};

type LocalWriter = unsafe extern "C" fn(*mut c_void, *const u8, usize) -> u8;

fn displayed_ticket(owner: &KirinMeasureDisplayOwner) -> Option<MeasureTicket> {
    match owner.display_state() {
        RunState::Ready(ticket) | RunState::Partial(ticket) => Some(ticket),
        _ => None,
    }
}

/// # Safety
/// The POST owner must be live and used only on the message thread. A token is
/// local presentation identity, not a permission to choose a destination.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_presentation(
    owner: *mut KirinMeasureDisplayOwner,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return 0;
        };
        displayed_ticket(owner).map_or(0, |ticket| owner.files.presentation(ticket))
    }))
    .unwrap_or(0)
}

/// # Safety
/// Same ownership and thread contract as file_presentation. The mode comes
/// from the actual visible MEASURE pane, not from a result's signal plan.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_presentation_for_mode(
    owner: *mut KirinMeasureDisplayOwner,
    mode: u8,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return 0;
        };
        if mode == 0 {
            return owner.auto_file.token;
        }
        let source = owner
            .adapter
            .current_result()
            .map(|result| result.document().source);
        use kirin_measure::measure_export::Source;
        if !matches!(
            (mode, source),
            (1, Some(Source::Sound { .. })) | (2, Some(Source::Signal))
        ) {
            return 0;
        }
        displayed_ticket(owner).map_or(0, |ticket| owner.files.presentation(ticket))
    }))
    .unwrap_or(0)
}

/// Measurement time from the accepted document, never the time the pane was opened.
///
/// # Safety
/// Same ownership and thread contract as file_presentation.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_result_time_ms(
    owner: *mut KirinMeasureDisplayOwner,
    presentation: u64,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return 0;
        };
        if presentation != 0 && presentation == owner.auto_file.token {
            return owner.auto_file.time;
        }
        if presentation == 0
            || displayed_ticket(owner).map(|t| owner.files.presentation(t)) != Some(presentation)
        {
            return 0;
        }
        owner
            .adapter
            .current_result()
            .map_or(0, |result| result.document().measured_at_unix_ms)
    }))
    .unwrap_or(0)
}

/// # Safety
/// Live, exclusively accessed POST owner on the message thread, following an
/// explicit user's Export action. The token must come from the visible result.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_prepare(
    owner: *mut KirinMeasureDisplayOwner,
    presentation: u64,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let mut request = 0;
        unsafe { kirin_hypha_measure_file_prepare_checked(owner, presentation, &mut request) };
        request
    }))
    .unwrap_or(0)
}

/// # Safety
/// Same as file_prepare. The output must be uniquely writable for one u64.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_prepare_checked(
    owner: *mut KirinMeasureDisplayOwner,
    presentation: u64,
    request_out: *mut u64,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(request_out) = (unsafe { request_out.as_mut() }) else {
            return 3;
        };
        *request_out = 0;
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return 0;
        };
        if presentation != 0 && presentation == owner.auto_file.token {
            return owner.auto_file.prepare(request_out);
        }
        let Some(ticket) = displayed_ticket(owner) else {
            return 0;
        };
        match owner
            .files
            .prepare_bridge(&mut owner.adapter, ticket, presentation)
        {
            Ok(id) => {
                *request_out = id;
                1
            }
            Err(PrepareExportError::NoCurrentResult) => 0,
            Err(PrepareExportError::Encode(ExportError::TooLarge)) => 2,
            Err(_) => 3,
        }
    }))
    .unwrap_or(3)
}

/// # Safety
/// Live, exclusively accessed POST owner on the message thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_cancel(
    owner: *mut KirinMeasureDisplayOwner,
    request_id: u64,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(owner) = (unsafe { owner.as_mut() }) else {
            return 0;
        };
        if owner.auto_file.take(request_id).is_some() {
            return 1;
        }
        owner
            .files
            .take_bridge(request_id)
            .is_some_and(|request| owner.cancel_selected_export(&request))
            .into()
    }))
    .unwrap_or(0)
}

/// # Safety
/// Live, exclusively accessed POST owner on the message thread. The callback
/// must do one synchronous local write to the user's confirmed destination.
/// Borrowed bytes can't escape the call; no re-entry, exceptions, or networking.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_write(
    owner: *mut KirinMeasureDisplayOwner,
    request_id: u64,
    writer: Option<LocalWriter>,
    destination: *mut c_void,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let (Some(owner), Some(writer)) = (unsafe { owner.as_mut() }, writer) else {
            return 0;
        };
        let Some(request) = owner.files.take_bridge(request_id) else {
            return 0;
        };
        match owner.write_selected_export(&request, |bytes| {
            if unsafe { writer(destination, bytes.as_ptr(), bytes.len()) } == 1 {
                Ok(())
            } else {
                Err(io::Error::other("local save rejected"))
            }
        }) {
            Ok(()) => 1,
            Err(SelectedExportError::StaleIntent) => 0,
            Err(SelectedExportError::LocalWrite(_)) => 2,
        }
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod auto_tests {
    use super::{
        super::{
            auto_file::*, kirin_hypha_measure_display_owner_create as create,
            kirin_hypha_measure_display_owner_destroy as destroy,
        },
        *,
    };
    use kirin_measure::{
        measure_auto_grid::GridGainTake,
        measure_auto_inventory::session::{
            self, bundle::file::*, Advance, AutoPlan, CaptureProof, ObservedMetrics, RunContext,
        },
        measure_export::{Plan, SignalKind, Source, Wrapper},
        measure_presentation::MeasureState,
        measure_probe_signal::program::resolve_cell,
        measure_result_owner::{MeasureResultOwner, MeasureRunContext},
    };
    use std::num::NonZeroU64 as Id;
    fn id(value: u64) -> Id {
        Id::new(value).unwrap()
    }
    fn packet() -> *mut c_void {
        packet_for_origin(
            "synthetic-host",
            "fixture-os",
            Wrapper::Vst3,
            "fixture-version",
        )
    }

    fn packet_for_origin(host: &str, os: &str, wrapper: Wrapper, daw_version: &str) -> *mut c_void {
        let mut origin = MeasureResultOwner::new().unwrap();
        let ticket = origin
            .begin(MeasureRunContext {
                project_hash: "fixture-project".into(),
                pre_instance_id: "fixture-pre".into(),
                post_instance_id: "fixture-post".into(),
                wrapper,
                sample_rate_hz: 48000,
                buffer_frames: 256,
                source: Source::Signal,
                plan: Plan {
                    id: "safety-91".into(),
                    signal: Some(SignalKind::Sweep),
                    seed: None,
                    levels_dbfs: vec![-60.],
                    frequencies_hz: vec![],
                    step_frames: vec![],
                    sync_prefix: None,
                    duration_samples: 9600,
                    repeats: 1,
                    delay_samples: None,
                    calibration_id: None,
                },
            })
            .unwrap();
        let mut s = session::begin_auto(
            RunContext {
                ticket,
                run: id(8),
                pair_epoch: id(2),
                host: host.into(),
                hypha_version: "1.1.60".into(),
                project_hash: "fixture-project".into(),
                pre_instance_id: "fixture-pre".into(),
                post_instance_id: "fixture-post".into(),
                os: os.into(),
                daw_version: daw_version.into(),
                wrapper,
                sample_rate: 48000,
                buffer_frames: 256,
                block_frames: None,
                calibration: None,
                delay_samples: 4.,
                resumed_runs: Vec::new(),
            },
            AutoPlan::Full,
        )
        .unwrap();
        let mut digest = [0; 32];
        let mut n = 0;
        for _ in 0..2 {
            let r = resolve_cell(s.next_cell().unwrap(), 48000, id(91), 8, 0.)
                .unwrap()
                .recipe;
            let t = s.next_recipe(r.clone()).unwrap();
            digest = r.program_digest;
            let mut takes = vec![];
            let mut evidence = vec![];
            for _ in 0..r.cell.repeats() {
                n += 1;
                takes.push(GridGainTake {
                    receipt: id(n),
                    gain_db: 0.0,
                });
                evidence.push(CaptureProof {
                    point: t.point,
                    receipt: id(n),
                    plan: id(91),
                    digest,
                    first: n as i64 * 50000,
                    clock: id(24),
                    epoch: id(31),
                    frames: r.frames,
                });
            }
            assert_eq!(
                s.accept(ObservedMetrics {
                    owner: ticket,
                    ticket: t,
                    qualified: true,
                    takes,
                    evidence
                }),
                Advance::More
            );
        }
        let part = Cursor::default().collect(&s).unwrap();
        let r = Receipt {
            session: 8,
            ordinal: 2,
            plan_id: 91,
            pair_epoch: 2,
            stage_run: 29,
            last_take: n,
            digest,
            kind: 10,
            qualifier: 0,
            limited_floor: false,
            lag_samples: vec![4.; 3],
            sweep_alignment_samples: None,
            measured: 2,
            missing: 0,
            total: s.counts().1 as u32,
            finished: false,
            metrics: vec![Metric {
                name: "loopback",
                unit: "samples",
                value: Some(4.),
                spread: None,
                range: None,
                basis: "raw",
                state: MeasureState::Measured,
            }],
        };
        Box::into_raw(Box::new((part, r))).cast()
    }

    type Output = (Vec<u8>, Vec<u8>);
    unsafe extern "C" fn record(
        p: *mut c_void,
        a: *const u8,
        n: usize,
        b: *const u8,
        m: usize,
    ) -> u8 {
        std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            let out = unsafe { &mut *p.cast::<Output>() };
            out.0 = unsafe { std::slice::from_raw_parts(a, n) }.to_vec();
            out.1 = unsafe { std::slice::from_raw_parts(b, m) }.to_vec();
            1
        }))
        .unwrap_or(0)
    }
    unsafe extern "C" fn partial(
        _: *mut c_void,
        _: *const u8,
        _: usize,
        _: *const u8,
        _: usize,
    ) -> u8 {
        std::panic::catch_unwind(|| 3).unwrap_or(0)
    }
    #[test]
    fn auto_file_is_bound_to_the_first_press_and_one_confirmed_write() {
        let p = create();
        assert!(!p.is_null());
        let mut name = b"Start pair".to_vec();
        unsafe {
            kirin_hypha_auto_begin(p, 8, name.as_ptr(), name.len());
            name.fill(b'X');
            assert_eq!(
                kirin_hypha_auto_accept(p, packet(), 8, 2, 29, 91, 2, 5, 0),
                0
            );
            assert_eq!(kirin_hypha_auto_seal(p, 8, 1), 0);
            assert_eq!(
                kirin_hypha_auto_accept(p, packet(), 8, 2, 29, 91, 2, 4, 0),
                1
            );
            assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, 0), 0);
            assert_eq!(kirin_hypha_auto_seal(p, 8, 0), 0);
            assert_eq!(kirin_hypha_auto_seal(p, 7, 1), 0);
            assert_eq!(kirin_hypha_auto_curves_begin(p, 8, 1), 1);
            assert_eq!(sample_curve(p, 5), 0);
            assert_eq!(kirin_hypha_auto_seal(p, 8, 1), 0);
            assert_eq!(kirin_hypha_auto_curves_begin(p, 8, 1), 1);
            assert_eq!(sample_curve(p, 4), 1);
            let token = kirin_hypha_auto_seal(p, 8, 1);
            assert_ne!(token, 0);
            assert_eq!(kirin_hypha_auto_matches(p, token, 8), 1);
            assert_eq!(kirin_hypha_auto_matches(p, token, 29), 0);
            assert_eq!(kirin_hypha_auto_matches(p, token + 1, 8), 0);
            assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, 0), token);
            for mode in [1, 2, 3] {
                assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, mode), 0);
            }
            let time = kirin_hypha_measure_result_time_ms(p, token);
            assert_ne!(time, 0);
            let mut out = Output::default();
            let ctx = std::ptr::addr_of_mut!(out).cast();
            let a = kirin_hypha_measure_file_prepare(p, token);
            assert_ne!(a, 0);
            assert_eq!(kirin_hypha_measure_file_cancel(p, a), 1);
            assert_eq!(kirin_hypha_measure_auto_write(p, a, Some(record), ctx), 0);
            let collision = kirin_hypha_measure_file_prepare(p, token);
            assert_ne!(collision, 0);
            assert_eq!(
                kirin_hypha_measure_auto_write(p, collision, Some(partial), ctx),
                3
            );
            assert_eq!(
                kirin_hypha_measure_auto_write(p, collision, Some(partial), ctx),
                0
            );
            assert_eq!(kirin_hypha_measure_file_presentation_for_mode(p, 0), token);
            let b = kirin_hypha_measure_file_prepare(p, token);
            assert_ne!(a, b);
            assert_ne!(b, collision);
            assert_eq!(kirin_hypha_measure_auto_write(p, b, Some(record), ctx), 1);
            assert_eq!(kirin_hypha_measure_auto_write(p, b, Some(record), ctx), 0);
            let data: serde_json::Value = serde_json::from_slice(&out.0).unwrap();
            assert_eq!(data["pair_name"], "Start pair");
            assert_eq!(data["measured_at_unix_ms"], time);
            assert_eq!(data["context"]["run"], 8);
            assert_eq!(data["reports"]["2"]["stage_run"], 29);
            assert_eq!(data["stopped"], true);
            assert_eq!(data["curves"][0]["basis"], "raw");
            let bins = data["curves"][0]["bins"].as_array().unwrap();
            assert_eq!(bins[0]["post"], 4.);
            assert_eq!(bins[0]["state"], "measured");
            assert_eq!(bins[1]["state"], "low_coherence");
            assert!(bins[1]["post"].is_null());
            assert!(out.1.starts_with(b"identity,ordinal,plan"));
            let pending = kirin_hypha_measure_file_prepare(p, token);
            kirin_hypha_auto_begin(p, 9, name.as_ptr(), name.len());
            assert_eq!(kirin_hypha_measure_file_prepare(p, token), 0);
            assert_eq!(
                kirin_hypha_measure_auto_write(p, pending, Some(record), ctx),
                0
            );
            assert_eq!(kirin_hypha_measure_result_time_ms(p, token), 0);
            assert_eq!(
                kirin_hypha_auto_accept(p, packet(), 8, 2, 29, 91, 2, 4, 0),
                0
            );
            destroy(p);
        }
    }
    include!("measure_display_auto_reader_fixture.rs");
    include!("measure_display_os_roundtrip_fixture.rs");
}
