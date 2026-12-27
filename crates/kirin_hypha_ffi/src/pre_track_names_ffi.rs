//! DAW track names of the PREs in the menu, apart from the candidate ABI and its identity.

use std::os::raw::c_char;
use std::panic::{catch_unwind, AssertUnwindSafe};

use kirin_measure::pre_candidates::published_pre_track_name;
use kirin_measure::{enumerate_live_pre_pair_choices_for_post_project_in_session, PlatformPaths};

use crate::identity_registry::read_shared_id;
use crate::KirinHyphaEngine;

/// 80 characters of at most 4 bytes each, and the terminator.
const TRACK_NAME_LEN: usize = 80 * 4 + 1;

#[repr(C)]
pub struct KirinPreTrackName {
    pub instance_id: [c_char; 65],
    pub track_name: [c_char; TRACK_NAME_LEN],
}

fn terminated<const N: usize>(value: &str) -> Option<[c_char; N]> {
    if value.len() >= N {
        return None; // never a shortened identity or a half character
    }
    let mut out = [0; N];
    for (slot, byte) in out.iter_mut().zip(value.bytes()) {
        *slot = byte as c_char;
    }
    Some(out)
}

/// PREs visible to this POST that currently publish a track name.
///
/// # Safety
/// A non-null handle must be live and out must hold at least cap writable elements.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_enumerate_pre_track_names(
    handle: *mut KirinHyphaEngine,
    out: *mut KirinPreTrackName,
    cap: usize,
) -> usize {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() || out.is_null() || cap == 0 {
            return 0;
        }
        let engine = unsafe { &*handle };
        let choices = enumerate_live_pre_pair_choices_for_post_project_in_session(
            &PlatformPaths::current_kirin_tmp_root(),
            &read_shared_id(&engine.project_hash_cell),
            &read_shared_id(&engine.daw_session_id_cell),
        );
        let mut count = 0;
        for choice in choices {
            if !kirin_measure::is_path_safe_component(&choice.instance_id) {
                continue;
            }
            let Some(track_name) =
                published_pre_track_name(&choice.path).and_then(|name| terminated(&name))
            else {
                continue;
            };
            let Some(instance_id) = terminated(&choice.instance_id) else {
                continue;
            };
            unsafe {
                out.add(count).write(KirinPreTrackName {
                    instance_id,
                    track_name,
                });
            }
            count += 1;
            if count == cap {
                break;
            }
        }
        count
    }))
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn track_name_rows_match_the_header_and_never_truncate() {
        assert_eq!(std::mem::size_of::<KirinPreTrackName>(), 65 + 321);
        assert_eq!(std::mem::offset_of!(KirinPreTrackName, track_name), 65);
        let longest = "\u{1f3a4}".repeat(80);
        assert!(terminated::<TRACK_NAME_LEN>(&longest).is_some());
        assert!(terminated::<65>(&"x".repeat(65)).is_none());
        assert_eq!(
            unsafe {
                kirin_hypha_enumerate_pre_track_names(std::ptr::null_mut(), std::ptr::null_mut(), 1)
            },
            0
        );
    }
}
