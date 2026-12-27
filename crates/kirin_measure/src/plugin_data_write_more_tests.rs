#[test]
fn invalid_optional_observation_does_not_fabricate_zero_or_poison_readback() {
    let mut frame=super::super::make_frame_optional_with_n(400,Some([f64::NAN;20]),Some(f64::INFINITY),Some(f64::NAN),-24.0,-24.0,3.0,Some(f64::NEG_INFINITY));
    assert!(frame.n_prime.is_none()&&frame.n_prime_total.is_none()&&frame.sharpness.is_none()&&frame.psr.is_none());
    let record=data(Role::Post);
    let root=tempfile::tempdir().unwrap();
    let paths=super::super::WriterPaths::build(root.path(),"synthetic-project","synthetic-instance",Role::Post,"2026-10-08T00:00:00Z");
    let mut writer=PluginDataWriter{paths,data:record};
    writer.set_session_aggregates(crate::engine::SessionSummary{lufs_i:Some(f64::NAN),lra:Some(f64::INFINITY),max_true_peak:Some(-24.0),..Default::default()});
    assert!(writer.data.lufs_i.is_none()&&writer.data.lra.is_none()&&writer.data.plr.is_none());
    writer.append_psb(500,[f64::NAN;20],true);
    assert!(writer.data.psb_snapshots.as_ref().is_none_or(Vec::is_empty));
    frame.n_prime=Some([1.0;20]);
    writer.data.frames.push(frame);
    writer.flush().unwrap();
    let read:PluginDataFile=serde_json::from_slice(&fs::read(&writer.paths.staging_path).unwrap()).unwrap();
    assert!(read.lufs_i.is_none()&&read.lra.is_none());
    assert!(super::super::verify_checksum(&read));
}

#[test]
fn a_record_without_psb_omits_the_field_and_reads_back() {
    let mut record = data(Role::Post);
    record.psb_snapshots = None;
    record.checksum = compute_checksum(&record).unwrap();
    let bytes = serde_json::to_vec(&record).unwrap();
    let value: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    assert!(value.get("psb_snapshots").is_none(), "Kirin OS rejects a null here");
    let read: PluginDataFile = serde_json::from_slice(&bytes).unwrap();
    assert!(read.psb_snapshots.is_none());
    assert!(super::super::verify_checksum(&read));
    // A record signed by an earlier build, with the field written as null, still verifies.
    let mut unsigned = record.clone();
    unsigned.checksum = String::new();
    let earlier = String::from_utf8(serde_json::to_vec(&unsigned).unwrap())
        .unwrap()
        .replacen("\"annotations\":", "\"psb_snapshots\":null,\"annotations\":", 1);
    let mut mac = <super::super::HmacSha256 as hmac::Mac>::new_from_slice(
        super::super::checksum::hmac_key(),
    )
    .unwrap();
    hmac::Mac::update(&mut mac, earlier.as_bytes());
    let mut old = record.clone();
    old.checksum = hex::encode(hmac::Mac::finalize(mac).into_bytes());
    assert!(super::super::verify_checksum(&old));
    old.sample_rate += 1;
    assert!(!super::super::verify_checksum(&old));
}

#[test]
fn n1851_record_psr_marker_preserves_legacy_absence() {
    let mut old=data(Role::Post);
    old.psr_window_ms=None;
    let mut new=data(Role::Post);
    new.psr_window_ms=Some(3000);
    let before=serde_json::to_value(&old).unwrap();
    assert!(before.get("psr_window_ms").is_none());
    assert_eq!(serde_json::to_value(&new).unwrap()["psr_window_ms"],3000);
    let decoded:PluginDataFile=serde_json::from_value(before).unwrap();
    assert_eq!(decoded.psr_window_ms,None);
    assert!(!decoded.same_psr_definition(&new));
    assert!(decoded.same_psr_definition(&old));
    assert!(new.same_psr_definition(&new));
    let mut future=new.clone();future.psr_window_ms=Some(4000);
    assert!(!new.same_psr_definition(&future));
    assert!(!future.same_psr_definition(&future));
    assert_original_bytes(old);
    assert_original_bytes(new);
}

// Explicitly run on a supervisor's isolated native/Rust test machine. The two generated
// 60-second stereo files are not user recordings and never go to a normal Record shelf.
#[test]
#[ignore = "60-second synthetic Record producer and readback oracle"]
fn synthetic_sixty_second_record_file_against_independent_truth() {
    use crate::engine::MeasureEngine;
    use crate::channel_layout::ChannelLayout;
    let folder=std::env::var_os("KIRIN_RECORD_TRUTH_DIR").expect("synthetic PCM and manifest");
    let folder=std::path::PathBuf::from(folder);
    let manifest=fs::read_to_string(folder.join("manifest.tsv")).unwrap();
    let expected:std::collections::BTreeMap<_,_>=manifest.lines().skip(1).filter_map(|line|{
        let r:Vec<_>=line.split('\t').collect();Some(((r[0].to_string(),r[1].to_string()),r[3].parse::<f64>().ok()?))
    }).collect();
    let mut failures=0;
    for name in ["steady","steps"] {
        let bytes=fs::read(folder.join(format!("{name}.f32"))).unwrap();
        assert_eq!(bytes.len(),48_000*60*2*4);
        let mut engine=MeasureEngine::new(48_000,ChannelLayout::stereo()).unwrap();
        let root=tempfile::tempdir().unwrap();
        let paths=super::super::WriterPaths::build(root.path(),"synthetic-project","synthetic-instance",Role::Post,"2026-10-08T00:00:00Z");
        let mut writer=PluginDataWriter{paths,data:data(Role::Post)};
        for (i,block) in bytes.as_chunks::<{4800*2*4}>().0.iter().enumerate() {
            let pcm:Vec<f64>=block.as_chunks::<4>().0.iter().map(|b|f64::from(f32::from_le_bytes(*b))).collect();
            if let Some(value)=engine.push(&pcm) {
                if let (Some(m),Some(tp),Some(crest))=(value.lufs_m,value.true_peak,value.crest) {
                    if [m,tp,crest].iter().all(|v|v.is_finite()) {
                        writer.append_frame_optional(((i+1)*100) as u64,value.n_prime,value.n_prime_total,value.sharpness,m,tp,crest,value.psr);
                    }
                }
            }
        }
        let summary=engine.finalize();
        writer.set_session_aggregates(summary);
        writer.flush().unwrap();
        assert!(!writer.paths.final_path.exists());
        let read:PluginDataFile=serde_json::from_slice(&fs::read(&writer.paths.staging_path).unwrap()).unwrap();
        assert!(super::super::verify_checksum(&read));
        let mut compare=|key:&str,scope:&str,actual:Option<f64>,tol:f64|{
            let Some(truth)=expected.get(&(scope.to_string(),key.to_string()))else{return};
            let pass=actual.is_some_and(|value|(value-truth).abs()<=tol);
            println!("N1764\t{scope}\t{key}\t{truth}\t{actual:?}\t{tol}\t{}",if pass{"PASS"}else{"FAIL"});
            if !pass{failures+=1;}
        };
        compare("lufs_i",name,read.lufs_i,0.1);
        compare("lra",name,read.lra,0.5);
        compare("plr",name,read.plr,0.15);
        compare("session_true_peak",name,summary.max_true_peak,0.1);
        compare("max_lufs_s",name,engine.max_lufs_s(),0.1);
        for frame in read.frames {
            let scope=format!("{name}/endpoint-{}",frame.t_ms*48);
            compare("t_ms",&scope,Some(frame.t_ms as f64),0.0);
            compare("lufs_m",&scope,Some(frame.lufs_m),0.1);
            compare("crest",&scope,Some(frame.crest),0.15);
            println!("N1764-TRACE-TP\t{scope}\t{}",frame.true_peak);
        }
    }
    assert_eq!(failures,0,"all observed comparisons printed above");
}
