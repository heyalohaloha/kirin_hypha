#[cfg(test)]
mod capture_generation_commit_tests {
    use super::*;
    use crate::{CaptureGeneration, CaptureGenerationMember, CaptureGenerationTransaction};

    #[test]
    fn pre_can_arm_from_preparing_generation_without_consumer_commit() {
        let base = tempfile::tempdir().unwrap();
        let generation = CaptureGeneration::new_for_members(
            "post-a".into(),
            "daw-a".into(),
            std::process::id(),
            vec![CaptureGenerationMember {
                project_hash: "project-a".into(),
                post_instance_id: "post-a".into(),
                pre_instance_id: "pre-a".into(),
                record_session_id: String::new(),
            }],
        );
        let mut transaction =
            CaptureGenerationTransaction::begin(base.path(), &generation).unwrap();
        transaction.stage().unwrap();
        let signal = record_signal::write_pending_claiming_expected_and_clock_for_generation(
            base.path(),
            "project-a",
            "post-a",
            "pre-a".into(),
            "daw-a".into(),
            None,
            &generation,
        )
        .unwrap();

        assert!(signal_generation_is_authorized(
            base.path(),
            "project-a",
            "post-a",
            "pre-a",
            &signal,
        ));
        assert!(
            crate::capture_generation::read_active_generation(base.path())
                .unwrap()
                .is_none(),
            "producer preparation must not expose an active Drop generation"
        );

        let member = generation.members.first().unwrap();
        let mut pre_claim = crate::record_writer_claim::claim_writer_for_generation(
            base.path(),
            &member.project_hash,
            &member.record_session_id,
            crate::plugin_data::Role::Pre,
            &member.pre_instance_id,
            &generation.capture_generation_id,
            generation.started_at_ms,
        )
        .unwrap();
        let mut post_claim = crate::record_writer_claim::claim_writer_for_generation(
            base.path(),
            &member.project_hash,
            &member.record_session_id,
            crate::plugin_data::Role::Post,
            &member.post_instance_id,
            &generation.capture_generation_id,
            generation.started_at_ms,
        )
        .unwrap();
        pre_claim.mark_ready().unwrap();
        post_claim.mark_ready().unwrap();
        transaction.commit_when_ready(Duration::ZERO).unwrap();
        assert!(
            !signal_generation_is_authorized(base.path(), "project-a", "post-a", "pre-a", &signal,),
            "active Drop roster must not retain producer start authority"
        );
    }
}
