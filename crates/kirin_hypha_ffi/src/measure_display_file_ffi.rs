//! U31: one confirmed *local* file write for the currently accepted POST result.
use super::{KirinMeasureDisplayOwner, MeasureTicket, RunState, SelectedExportError};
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
    let Some(owner) = (unsafe { owner.as_mut() }) else {
        return 0;
    };
    displayed_ticket(owner).map_or(0, |ticket| owner.files.presentation(ticket))
}

/// # Safety
/// Live, exclusively accessed POST owner on the message thread, following an
/// explicit user's Export action. The token must come from the visible result.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_prepare(
    owner: *mut KirinMeasureDisplayOwner,
    presentation: u64,
) -> u64 {
    let Some(owner) = (unsafe { owner.as_mut() }) else {
        return 0;
    };
    displayed_ticket(owner)
        .and_then(|ticket| {
            owner
                .files
                .prepare_bridge(&mut owner.adapter, ticket, presentation)
        })
        .unwrap_or(0)
}

/// # Safety
/// Live, exclusively accessed POST owner on the message thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_file_cancel(
    owner: *mut KirinMeasureDisplayOwner,
    request_id: u64,
) -> u8 {
    let Some(owner) = (unsafe { owner.as_mut() }) else {
        return 0;
    };
    owner
        .files
        .take_bridge(request_id)
        .is_some_and(|request| owner.cancel_selected_export(&request))
        .into()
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
}
