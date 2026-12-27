#[test]
fn n1754_sound_pcm_values_use_same_aperture() {
    use kirin_measure::{channel_layout::ChannelLayout, meter_session::MeterSession,
        CaptureClockSource, MeterClockStart};
    // Independent Python BS.1770 K-filter convolution, 997Hz, 0.1 peak, zero initial state.
    let cases=[(44100_u32,-23.008766525451392),(48000,-23.009335286459113),
        (88200,-23.011480159988597),(96000,-23.01161851114156),
        (176400,-23.01213689156264),(192000,-23.012169854293468)];
    for (rate,want) in cases {
        let frames=(rate*4/10) as usize;
        let gain=10_f64.powf(-3.7/20.);
        let mut pre=MeterSession::new_in_epoch(rate,ChannelLayout::mono(),1).unwrap();
        let mut post=MeterSession::new_in_epoch(rate,ChannelLayout::mono(),2).unwrap();
        for start in (0..frames).step_by(256) {
            let end=(start+256).min(frames);
            let pcm:Vec<f64>=(start..end).map(|i|0.1*(std::f64::consts::TAU*997.*i as f64/f64::from(rate)).sin()).collect();
            let processed:Vec<f64>=pcm.iter().map(|x|x*gain).collect();
            let clk=MeterClockStart {position_samples:Some(start as i64),playback_start:Some(0),
                source:CaptureClockSource::ProjectTimeline,epoch:Some(1),..Default::default()};
            assert!(pre.push_active_at(&pcm,clk));
            assert!(post.push_active_at(&processed,clk));
        }
        let p=pre.time_raw_latest().expect("400ms PRE complete").wire;
        let q=post.time_raw_latest().expect("400ms POST complete").wire;
        assert!(p.window_proven(0)&&q.window_proven(0));
        assert_eq!(p.endpoint,Some(frames as i64));
        assert_eq!(p.exact_key(),q.exact_key());
        let a=p.values[0].unwrap();let b=q.values[0].unwrap();let d=b-a;
        assert!((a-want).abs()<=0.1,"PRE {rate}: {a} vs {want}");
        assert!((b-(want-3.7)).abs()<=0.1,"POST {rate}: {b} vs {}",want-3.7);
        assert!((d+3.7).abs()<=1e-9,"DELTA {rate}: {d}");
        // Build the saver-facing view from *actual* raw points; this is not a join-path test.
        let (mut view,_)=example();
        view.pre_span=p.span;view.post_span=q.span;view.pre_run=p.run;view.post_run=q.run;
        view.cutoff=q.observed;view.paired_pre=Some(p);
        let mut joined=q;joined.values[0]=Some(d);
        view.point=Some(TimeRawPoint {wire:joined,completed:Instant::now()});
        let last=SoundPairPoint {observed:q.observed,pre_lufs_m:a,post_lufs_m:b,delta_lu:d};
        unsafe {
            let owner=kirin_hypha_measure_display_owner_create();
            assert!(!owner.is_null());
            assert!((*owner).observe_sound(&view,last,host()).is_some());
            let token=kirin_hypha_measure_file_presentation_for_mode(owner,1);
            let request=kirin_hypha_measure_file_prepare(owner,token);
            assert_ne!(request,0);
            let mut actual=Vec::<u8>::new();
            assert_eq!(kirin_hypha_measure_file_write(owner,request,Some(sink),std::ptr::from_mut(&mut actual).cast()),1);
            let json:serde_json::Value=serde_json::from_slice(&actual).unwrap();
            // The file holds the shortest digits of the value; this reader may be one step of f64 off.
            for (i,v) in [a,b,d].iter().enumerate(){let r=json["results"][i]["value"].as_f64().unwrap();assert!((r-v).abs()<=v.abs()*f64::EPSILON,"{r} {v}");}
            assert_eq!(json["plan"]["duration_samples"].as_u64(),Some(frames as u64));
            println!("SOUND_PCM\t{rate}\t{a}\t{b}\t{d}\tPASS");
            kirin_hypha_measure_display_owner_destroy(owner);
        }
    }
}
