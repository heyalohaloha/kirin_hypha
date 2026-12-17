//! Presentation-only projection of the PRE identity already read on the POST IO worker.
use super::*;
use chrono::{DateTime, FixedOffset, Utc};

pub(super) struct PairHeading {
    instance: String,
    project: String,
    session: String,
    generation: u64,
    name: String,
    written: DateTime<FixedOffset>,
}

impl PairHeading {
    pub(super) fn from_read(
        target: &MeterHistoryTarget,
        identity: &wire::PreIdentity,
    ) -> Option<Self> {
        if identity.instance_id != target.pre_instance_id
            || identity.watch_owner_id.is_empty()
            || !crate::path_identity::is_path_safe_component(&identity.daw_session_id)
        {
            return None;
        }
        let name = identity
            .name
            .as_deref()
            .filter(|v| !v.trim().is_empty() && v.len() < 64 && !v.chars().any(char::is_control))?;
        Some(Self {
            instance: identity.instance_id.clone(),
            project: target
                .instance_dir
                .parent()?
                .file_name()?
                .to_str()?
                .to_owned(),
            session: identity.daw_session_id.clone(),
            generation: target.post_binding.as_ref()?.generation,
            name: name.to_owned(),
            written: DateTime::parse_from_rfc3339(identity.t.as_deref()?).ok()?,
        })
    }

    fn name(
        &self,
        project: &str,
        instance: &str,
        session: &str,
        generation: u64,
        now: DateTime<Utc>,
    ) -> Option<&str> {
        let age = now - self.written.with_timezone(&Utc);
        (!session.is_empty()
            && self.project == project
            && self.instance == instance
            && self.session == session
            && self.generation == generation
            && age >= chrono::TimeDelta::zero()
            && age < chrono::TimeDelta::seconds(crate::io_thread_post::NO_PRE_SECS))
        .then_some(self.name.as_str())
    }
}

impl MeterDeltaHistoryExchange {
    pub(super) fn observe_pair_heading(&self, value: Option<PairHeading>) {
        *lock_recover(&self.pair_heading) = value;
    }

    /// Local editor reads only this cache. No discovery, file read, pairing or write.
    pub fn pair_heading_name(
        &self,
        project: &str,
        instance: &str,
        session: &str,
        generation: u64,
    ) -> Option<String> {
        let heading = self.pair_heading.try_lock().ok()?;
        heading
            .as_ref()?
            .name(project, instance, session, generation, Utc::now())
            .map(str::to_owned)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rename_needs_the_exact_fresh_current_session_and_pair() {
        let now = Utc::now();
        let mut identity = wire::PreIdentity {
            instance_id: "pre".into(),
            watch_owner_id: "owner".into(),
            daw_session_id: "s1".into(),
            signal_state: "inactive".into(),
            name: Some("Before".into()),
            t: Some(now.to_rfc3339()),
        };
        let target = MeterHistoryTarget::from_pre_json("pre".into(), Path::new("p/pre/pre.json"))
            .unwrap()
            .with_post_binding("post-owner", "post", 5, 1.0)
            .unwrap();
        let before = PairHeading::from_read(&target, &identity).unwrap();
        assert_eq!(before.name("p", "pre", "s1", 5, now), Some("Before"));
        identity.name = Some("Renamed".into());
        let after = PairHeading::from_read(&target, &identity).unwrap();
        assert_eq!(after.name("p", "pre", "s1", 5, now), Some("Renamed"));
        assert!(after.name("p", "pre", "s2", 5, now).is_none());
        assert!(after.name("p", "other", "s1", 5, now).is_none());
        assert!(after.name("p", "pre", "s1", 6, now).is_none());
        assert!(after
            .name("p", "pre", "s1", 5, now + chrono::TimeDelta::seconds(10))
            .is_none());
        assert!(after
            .name("p", "pre", "s1", 5, now - chrono::TimeDelta::seconds(1))
            .is_none());
        identity.name = None;
        assert!(PairHeading::from_read(&target, &identity).is_none());
    }
}
