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
        let source = owner
            .adapter
            .current_result()
            .map(|result| result.document().source);
        use kirin_measure::measure_export::Source;
        // AUTO is not yet presenting its own accepted recipe output. Its pane
        // must not adopt whichever individual SOUND / SIGNAL result was last saved.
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
