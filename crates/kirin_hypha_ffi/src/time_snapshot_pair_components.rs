fn comparison_matches(
    view: &TimeComparisonView,
    authority: &Authority,
    span: TimeSourceSpan,
) -> bool {
    let Some(exact) = authority.pair.exact.as_ref() else {
        return false;
    };
    view.binding_revision == exact.generation
        && view.pre_instance_id == exact.pre_instance_id
        && view.project_hash == exact.project_hash
        // The confirmed exact PRE locator may be in a different role-local project shelf.
        // Pair resolution owns scope admission; this packet must match that PRE locator.
        && view.owner_id == authority.owner
        && view.post_instance_id == authority.post_id
        && view.claimed_at_bits == authority.claim
        && view.post_span == span
}

fn absolute(
    point: Option<&TimeRawPoint>,
    target: u8,
    active: bool,
    now: Instant,
    span: TimeSourceSpan,
    count: usize,
) -> KirinTimeComponentV2 {
    let current = point
        .map(|p| KirinTimeCurrentV2::raw(p, target, active, now))
        .unwrap_or(KirinTimeCurrentV2 {
            span: span.into(),
            target,
            state: if active {
                KIRIN_TIME_CURRENT_WAITING
            } else {
                KIRIN_TIME_CURRENT_STOPPED
            },
            ..Default::default()
        });
    KirinTimeComponentV2 {
        history_count: count as u32,
        history_hold: u8::from(current.state != KIRIN_TIME_CURRENT_LIVE),
        current,
        ..Default::default()
    }
}

fn compared(
    view: Option<&TimeComparisonView>,
    authority: &Authority,
    span: TimeSourceSpan,
    local: Option<&TimeRawPoint>,
    active: bool,
    now: Instant,
    count: usize,
) -> KirinTimeComponentV2 {
    let mut component = absolute(None, KIRIN_TARGET_DELTA, active, now, span, count);
    component.binding_revision = authority.pair.generation;
    let Some(view) = view.filter(|v| comparison_matches(v, authority, span)) else {
        return component;
    };
    component.reason = view.reason as u8;
    component.current.cutoff = view.cutoff;
    component.pre_span = view.pre_span.into();
    component.pre_run = view.pre_run;
    component.locator_identity = opaque((&view.project_hash, &view.pre_instance_id));
    component.owner_identity = opaque((&view.owner_id, &view.post_instance_id));
    component.claim_identity = opaque(view.claimed_at_bits);
    if let Some(point) = &view.point {
        component.current = KirinTimeCurrentV2::raw(point, KIRIN_TARGET_DELTA, active, now);
        let fresh_axis = current::same_live_axis(view, span, local);
        if !fresh_axis || view.reason != TimeComparisonReason::Active {
            component.current.state = if active {
                KIRIN_TIME_CURRENT_MISSING
            } else {
                KIRIN_TIME_CURRENT_STOPPED
            };
            component.current.values = [f64::NAN; 6];
            component.current.finite_mask = 0;
        } else if let Some(latest) = local {
            // A known newer None is immediate absence, not normal publication lag.
            for i in 0..6 {
                if latest.wire.values[i].is_none() {
                    component.current.values[i] = f64::NAN;
                    component.current.finite_mask &= !(1 << i);
                }
            }
        }
    } else if view.reason != TimeComparisonReason::Waiting {
        component.current.state = if active {
            KIRIN_TIME_CURRENT_MISSING
        } else {
            KIRIN_TIME_CURRENT_STOPPED
        };
    }
    if component.current.state == KIRIN_TIME_CURRENT_LIVE && component.current.finite_mask == 0 {
        component.current.state = KIRIN_TIME_CURRENT_MISSING;
    }
    component.history_hold = u8::from(component.current.state != KIRIN_TIME_CURRENT_LIVE);
    component
}
