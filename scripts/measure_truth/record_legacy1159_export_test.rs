// Append only to plugin_data_write_tests.rs in a git-archive copy of 68af3ee6...,
// then run this ignored test explicitly on the supervisor's Rust test machine.
// Uses the old writer unmodified; never any user's original Record.
#[test]
#[ignore = "export synthetic 1.1.59 writer fixtures into explicitly supplied temporary directory"]
fn export_synthetic_1159_record_shapes() {
    let out=std::path::PathBuf::from(std::env::var_os("KIRIN_SYNTHETIC_1159_OUTPUT").expect("temporary output directory"));
    assert!(out.is_dir());
    for full in [false,true] {
        let work=tempfile::tempdir().unwrap();
        let paths=super::super::WriterPaths::build(work.path(),"synthetic-project","synthetic-instance",Role::Post,"2026-10-08T00:00:00Z");
        let mut writer=PluginDataWriter{paths,data:data(Role::Post)};
        writer.append_frame(400,[1.0;20],1.0,-24.0,-24.0,3.0,None);
        if full { writer.set_session_aggregates(crate::engine::SessionSummary{lufs_i:Some(-24.04),lra:Some(0.0),max_true_peak:Some(-23.98),..Default::default()}); }
        // Shape fixture, not a completed two-machine Record acceptance. The same old writer's
        // serializer creates the bytes; lifecycle is a synthetic closed shape for parser tests.
        writer.data.status=super::super::Status::Closed;
        writer.flush().unwrap();
        let raw=fs::read(&writer.paths.staging_path).unwrap();
        let parsed:PluginDataFile=serde_json::from_slice(&raw).unwrap();
        assert!(super::super::verify_checksum(&parsed));
        let destination=out.join(if full{"synthetic-1159-summary.json"}else{"synthetic-1159-no-summary.json"});
        // Never overwrite a previous fixture artifact.
        use std::io::Write;
        std::fs::OpenOptions::new().write(true).create_new(true).open(destination).unwrap().write_all(&raw).unwrap();
    }
}
