use super::*;
use kirin_measure::pair_claim_index::PairClaim;
use kirin_measure::watch_playback_pass::w5::{W5Binding, W5PreCoverage, W5PreInterval};
use std::sync::OnceLock;
use uuid::Uuid;

#[repr(C)]
pub struct W5Locator {
    project: [c_char; 65],
    instance: [c_char; 65],
}

fn matches(field: &[c_char], value: &str) -> bool {
    field.iter().position(|&c| c == 0) == Some(value.len())
        && field.iter().zip(value.bytes()).all(|(&a, b)| a as u8 == b)
}

fn words(id: &Uuid) -> [u64; 2] {
    let (a, b) = id.as_u64_pair();
    [a, b]
}

fn prepare_w5_binding(
    exact: &ExactPairBindingSnapshot,
    claim: &PairClaim,
    mapped: &W5Locator,
    pre_owner: [u64; 2],
    rate: u32,
    channels: u32,
    floor: u64,
) -> Option<W5Binding> {
    if !matches(&mapped.project, &exact.project_hash)
        || !matches(&mapped.instance, &exact.pre_instance_id)
        || claim.pre_instance_id != exact.pre_instance_id
        || pre_owner.contains(&0)
        || claim.host_process_id != std::process::id()
        || !claim.pair_claimed_at().is_finite()
        || claim.pair_claimed_at() <= 0.0
        || rate == 0
        || !(1..=2).contains(&channels)
    {
        return None;
    }
    static HOST: OnceLock<Uuid> = OnceLock::new();
    Some(W5Binding {
        host_incarnation: words(HOST.get_or_init(Uuid::new_v4)),
        binding_revision: exact.generation,
        pre_owner,
        post_owner: words(&Uuid::parse_str(&claim.pair_owner_id).ok()?),
        claim: claim.pair_claimed_at_bits,
        rate,
        channels,
        pre_floor: floor,
    })
}

/// # Safety
/// Non-RT. Pointers name one live engine, complete immutable mapping stamp and writable result.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_prepare_w5_binding(
    handle: *mut KirinHyphaEngine,
    mapped: *const W5Locator,
    a: u64,
    b: u64,
    rate: u32,
    channels: u32,
    floor: u64,
    out: *mut W5Binding,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let (Some(engine), Some(mapped), Some(out)) = (
            unsafe { handle.as_ref() },
            unsafe { mapped.as_ref() },
            unsafe { out.as_mut() },
        ) else {
            return false;
        };
        if engine.sample_rate != rate || engine.num_channels != channels as usize {
            return false;
        }
        engine
            .pair_owner
            .with_current_claim(|claim| {
                let authority = engine.pair_binding.try_observation_snapshot()?;
                let exact = authority.exact?;
                let identity = engine.identity.try_lock().ok()?;
                if !authority.selection_intent
                    || claim.pair_owner_id != engine.pair_owner.owner_id()
                    || claim.project_hash != identity.project_hash
                    || claim.post_instance_id != identity.instance_id
                    || claim.pair_claimed_at_bits
                        != kirin_measure::pair_claim_index::read_pair_claimed_at(
                            &engine.pair_claimed_at,
                        )?
                        .to_bits()
                {
                    return None;
                }
                prepare_w5_binding(&exact, claim, mapped, [a, b], rate, channels, floor)
            })
            .is_some_and(|binding| {
                *out = binding;
                true
            })
    }))
    .unwrap_or(false)
}

/// # Safety
/// Non-null pointers must name the live POST engine and complete binding descriptors.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_w5_admits(
    handle: *const KirinHyphaEngine,
    observed: *const W5Binding,
    current: *const W5Binding,
    a: u64,
    b: u64,
    serial: u64,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let (Some(engine), Some(old), Some(now)) = (
            unsafe { handle.as_ref() },
            unsafe { observed.as_ref() },
            unsafe { current.as_ref() },
        ) else {
            return false;
        };
        old.admits(now, [a, b], serial) && engine.pair_binding.generation() == now.binding_revision
    }))
    .unwrap_or(false)
}

/// # Safety
/// Non-null pointers must name complete immutable values for this call only.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_w5_covers_pre(
    selected: *const W5Binding,
    covered: *const W5PreCoverage,
    requested: *const W5PreInterval,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let (Some(selected), Some(covered), Some(requested)) = (
            unsafe { selected.as_ref() },
            unsafe { covered.as_ref() },
            unsafe { requested.as_ref() },
        ) else {
            return false;
        };
        covered.covers(selected, requested)
    }))
    .unwrap_or(false)
}
