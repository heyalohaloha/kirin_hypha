fn expired(plan: &Plan, now: Clock) -> bool {
    now.wall_ms < plan.accepted_wall_ms
        || now.mono_ms < plan.accepted_mono_ms
        || now.wall_ms >= plan.expires_wall_ms
        || now.mono_ms >= plan.expires_mono_ms
}
fn blocked(now: &Now) -> Option<Code> {
    let c = now.conditions;
    if !c.enabled {
        return Some(Code::Off);
    }
    if now.editor_generation.is_none() || now.visible_page.is_none() {
        return Some(Code::Closed);
    }
    if c.record {
        return Some(Code::BusyRecord);
    }
    if c.blind {
        return Some(Code::BusyBlind);
    }
    if c.listen {
        return Some(Code::BusyListen);
    }
    if c.offline {
        return Some(Code::BusyOffline);
    }
    if c.restoring {
        return Some(Code::BusyRestore);
    }
    if now
        .user_touch_mono_ms
        .is_some_and(|last| now.clock.mono_ms < last || now.clock.mono_ms - last < HANDS)
    {
        return Some(Code::BusyUser);
    }
    None
}
fn evaluate(request: &Envelope, now: &Now, registry: Registry<'_>) -> Decision {
    let reject = Decision::Decline;
    if !request.target.valid()
        || request.issuer.product != "kirin-os"
        || !identifier(&request.issuer.device)
        || !identifier(&request.issuer.epoch)
        || !(1..=TTL).contains(&request.ttl_ms)
        || request.issued_at_ms > now.clock.wall_ms
    {
        return reject(Code::Invalid);
    }
    if request.target != now.target {
        return reject(Code::NotTarget);
    }
    let Some(expires) = request.issued_at_ms.checked_add(request.ttl_ms) else {
        return reject(Code::Invalid);
    };
    let remaining = expires.saturating_sub(now.clock.wall_ms);
    if remaining == 0 {
        return reject(Code::Expired);
    }
    if request.version != 1 {
        return reject(Code::Unsupported);
    }
    let Some((_, decode)) = registry.iter().find(|(kind, _)| *kind == request.kind) else {
        return reject(Code::Unsupported);
    };
    let Some(page) = decode(&request.fields) else {
        return reject(Code::Invalid);
    };
    if let Some(code) = blocked(now) {
        return reject(code);
    }
    if now.visible_page.as_ref() == Some(&page) {
        return Decision::AlreadyCurrent;
    }
    let Some(generation) = now.editor_generation else {
        return reject(Code::Closed);
    };
    let Some(expires_mono_ms) = now.clock.mono_ms.checked_add(remaining) else {
        return reject(Code::Invalid);
    };
    Decision::Apply(Plan {
        id: request.request_id.clone(),
        target: request.target.clone(),
        generation,
        page,
        expires_wall_ms: expires,
        accepted_wall_ms: now.clock.wall_ms,
        expires_mono_ms,
        accepted_mono_ms: now.clock.mono_ms,
    })
}
