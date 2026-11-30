use super::{KirinAnalysisOwners, KIRIN_ANALYSIS_OWNER_NAME_CAPACITY, KIRIN_ANALYSIS_SLOT_COUNT};

pub(super) fn to_c_analysis_owners(
    owner_names: [String; kirin_measure::ANALYSIS_SLOT_COUNT],
    occupied: u8,
) -> KirinAnalysisOwners {
    let mut out = KirinAnalysisOwners {
        count: 0,
        occupied: if usize::from(occupied) <= KIRIN_ANALYSIS_SLOT_COUNT {
            occupied
        } else {
            0
        },
        reserved: [0; 6],
        names: [[0; KIRIN_ANALYSIS_OWNER_NAME_CAPACITY]; KIRIN_ANALYSIS_SLOT_COUNT],
    };
    for owner_name in owner_names.into_iter().filter(|name| !name.is_empty()) {
        if out.count as usize >= KIRIN_ANALYSIS_SLOT_COUNT {
            break;
        }
        let bytes = owner_name.as_bytes();
        if bytes.len() >= KIRIN_ANALYSIS_OWNER_NAME_CAPACITY {
            continue;
        }
        let index = out.count as usize;
        out.names[index][..bytes.len()].copy_from_slice(bytes);
        out.count += 1;
    }
    out
}
