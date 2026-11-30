//! Construct an already-admitted local action, with no request file, parser, IO or host.
use super::*;

pub(in crate::watch_link) fn admitted(
    page: super::super::WatchView,
    generation: u64,
    sample: Clock,
    expired: bool,
) -> (Target, State, Action) {
    let target = Target {
        instance_id: "local".into(),
        daw_session_id: "local-session".into(),
        host_process_id: 1,
        watch_owner_id: "00000000-0000-4000-8000-000000000001".into(),
    };
    let admitted_interval = if expired { 0 } else { 60_000 };
    let plan = Plan {
        id: "local-test".into(),
        target: target.clone(),
        generation,
        page: page.request_page(),
        enabled_since: sample,
        expires_wall_ms: sample.wall_ms + admitted_interval,
        accepted_wall_ms: sample.wall_ms,
        expires_mono_ms: sample.mono_ms + admitted_interval,
        accepted_mono_ms: sample.mono_ms,
    };
    let mut state = State::default();
    state.bind_owner(&target);
    state.remember(plan.request_id());
    state.acting = Some(plan.clone());
    let action = Action {
        before: plan.page.clone(),
        plan,
    };
    (target, state, action)
}
