use super::*;

fn config(generation: u64) -> Config {
    Config {
        size: size_of::<Config>() as u32,
        version: ABI,
        rate: 48_000,
        channels: 2,
        scope: 0,
        mode: 0,
        mask: 255,
        reserved: 0,
        generation,
    }
}

fn interval(sequence: u64) -> Interval {
    Interval {
        size: size_of::<Interval>() as u32,
        version: ABI,
        rate: 48_000,
        channels: 2,
        role: 1,
        clock_kind: 1,
        generation: 1,
        owner: 25,
        clock_id: 30,
        timeline_epoch: 4,
        selection: 2,
        mapping: 3,
        gain_epoch: 5,
        sequence,
        host_start: -20 + (sequence as i64 - 1) * 240,
        host_end: -20 + sequence as i64 * 240,
        source_start: 110 + (sequence as i64 - 1) * 240,
        source_end: 110 + sequence as i64 * 240,
    }
}

unsafe fn read(h: *mut Handle, generation: u64, out: &mut Summary) -> i32 {
    kirin_hypha_ref_board_v1_read(
        h,
        &ReadRequest {
            size: size_of::<ReadRequest>() as u32,
            version: ABI,
            kind: 0,
            out_bytes: size_of::<Summary>() as u32,
            generation,
            sequence: 0,
        },
        (out as *mut Summary).cast(),
    )
}

#[test]
fn rejects_wrong_abi_and_invalid_input_without_old_readout() {
    unsafe {
        let mut h = ptr::null_mut();
        let mut c = config(1);
        c.version = 2;
        assert_eq!(kirin_hypha_ref_board_v1_create(&c, &mut h), WRONG_ABI);
        assert!(h.is_null());
        c = config(1);
        c.rate = 768_000;
        assert_eq!(kirin_hypha_ref_board_v1_create(&c, &mut h), INVALID);
        assert!(h.is_null());
        assert_eq!(
            kirin_hypha_ref_board_v1_create(ptr::null(), &mut h),
            INVALID
        );
        assert_eq!(kirin_hypha_ref_board_v1_create(&config(0), &mut h), INVALID);
        assert_eq!(kirin_hypha_ref_board_v1_create(&config(1), &mut h), OK);
        let mut out = Summary::default();
        let pcm = [0.1; 480];
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 480, &interval(1)),
            OK
        );
        assert_eq!(read(h, 1, &mut out), OK);
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, ptr::null(), 480, &interval(2)),
            INVALID
        );
        assert_eq!(read(h, 1, &mut out), UNREADY);
        assert_eq!(out.valid_bits, 0);
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 479, &interval(2)),
            INVALID
        );
        let mut pcm = pcm;
        pcm[239] = f32::NAN;
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 480, &interval(2)),
            INVALID
        );
        let mut i = interval(2);
        i.role = 0;
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 480, &i),
            INVALID
        );
        kirin_hypha_ref_board_v1_drop(h);
    }
}

#[test]
fn exact_range_role_and_generation_do_not_cross_receipts() {
    unsafe {
        let mut h = ptr::null_mut();
        let pcm = [0.1; 480];
        assert_eq!(kirin_hypha_ref_board_v1_create(&config(1), &mut h), OK);
        for seq in 1..=60 {
            assert_eq!(
                kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 480, &interval(seq)),
                OK
            );
        }
        let mut out = Summary::default();
        assert_eq!(read(h, 1, &mut out), OK);
        assert_eq!(out.identity[7], 60);
        assert_eq!(out.format[2], 1);
        // The first native cell is truncated (-20..0) and 60 packets
        // reach only 14,380. Two whole 4,800-frame cells are not 300 ms.
        assert_eq!(out.warm_cells, 2);
        assert_eq!(out.valid_bits & 1, 0);
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), pcm.len(), &interval(61)),
            OK
        );
        assert_eq!(read(h, 1, &mut out), OK);
        assert_eq!(out.identity[7], 61);
        assert_eq!(out.warm_cells, 3);
        assert_ne!(out.valid_bits & 1, 0);
        assert_eq!(
            (out.windows[0].host_start, out.windows[0].host_end),
            (0, 14_400)
        );
        assert_eq!(
            (out.windows[0].source_start, out.windows[0].source_end),
            (130, 14_530)
        );
        let mut request = ReadRequest {
            size: 32,
            version: ABI,
            kind: 1,
            out_bytes: size_of::<Spectrum>() as u32,
            generation: 1,
            sequence: 59,
        };
        let mut spectrum = std::mem::MaybeUninit::<Spectrum>::uninit();
        assert_eq!(
            kirin_hypha_ref_board_v1_read(h, &request, spectrum.as_mut_ptr().cast()),
            STALE
        );
        request.generation = 0;
        assert_eq!(
            kirin_hypha_ref_board_v1_read(h, &request, spectrum.as_mut_ptr().cast()),
            INVALID
        );
        let mut c = config(2);
        c.rate = 96_000;
        assert_eq!(kirin_hypha_ref_board_v1_reset(h, &c, 2), OK);
        assert_eq!(read(h, 1, &mut out), STALE);
        assert_eq!(read(h, 2, &mut out), UNREADY);
        let mut i = interval(62);
        i.role = 2;
        i.rate = 96_000;
        i.generation = 2;
        assert_eq!(kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), 480, &i), OK);
        assert_eq!(read(h, 2, &mut out), OK);
        assert_eq!(
            (out.format[0], out.format[2], out.valid_bits),
            (96_000, 2, 0)
        );
        kirin_hypha_ref_board_v1_drop(h);
    }
}

#[test]
fn another_worker_cannot_drop_board_and_owner_drop_does_not_reset_a() {
    use kirin_measure::MeasureEngine;
    let c = config(1);
    let mut a = MeasureEngine::new(c.rate, c.native().unwrap().layout).unwrap();
    let pcm = [0.1_f32; 480];
    // The A engine publishes counts on native 100 ms boundaries, not
    // merely because a 240-frame Board packet was delivered.
    let a_pcm = [0.1_f64; 9_600];
    let _ = a.push(&a_pcm);
    let before = a.total_frames();

    unsafe {
        let mut h = ptr::null_mut();
        assert_eq!(kirin_hypha_ref_board_v1_create(&c, &mut h), OK);
        assert_eq!(
            kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), pcm.len(), &interval(1)),
            OK
        );
        let address = h as usize;
        // No other call overlaps this foreign call; its pointer still points to
        // a live allocation. The wrong thread is never allowed to retire it.
        std::thread::spawn(move || {
            let h = address as *mut Handle;
            let mut out = Summary::default();
            assert_eq!(read(h, 1, &mut out), WRONG_THREAD);
            kirin_hypha_ref_board_v1_drop(h);
        })
        .join()
        .unwrap();
        let mut out = Summary::default();
        assert_eq!(read(h, 1, &mut out), OK);
        kirin_hypha_ref_board_v1_drop(h);
    }
    let _ = a.push(&a_pcm);
    assert_eq!(a.total_frames(), before + 4_800);
}

#[test]
fn withholding_an_unsettled_callback_clears_then_rewarms_only_the_new_span() {
    unsafe {
        let mut h = ptr::null_mut();
        let pcm = [0.1_f32; 480];
        let mut out = Summary::default();
        assert_eq!(kirin_hypha_ref_board_v1_create(&config(1), &mut h), OK);
        for seq in 1..=61 {
            assert_eq!(
                kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), pcm.len(), &interval(seq)),
                OK
            );
        }
        assert_eq!(read(h, 1, &mut out), OK);
        assert_ne!(out.valid_bits & 1, 0);

        // Producer withholds callback 62 because the actual render was unsettled.
        // Model the worker invalidation without feeding an estimated gain.
        assert_eq!(kirin_hypha_ref_board_v1_reset(h, &config(2), 2), OK);
        assert_eq!(read(h, 1, &mut out), STALE);
        assert_eq!(read(h, 2, &mut out), UNREADY);
        assert_eq!(out.valid_bits, 0);
        for seq in 63..=142 {
            let mut i = interval(seq);
            // Reset changes generation but retains the producer's sequence floor.
            i.generation = 2;
            assert_eq!(
                kirin_hypha_ref_board_v1_push(h, pcm.as_ptr(), pcm.len(), &i),
                OK
            );
        }
        assert_eq!(read(h, 2, &mut out), OK);
        assert_ne!(out.valid_bits & 1, 0);
        // The first whole cell of the new run starts at 19,200, after
        // the truncated 14,860..19,200 segment; never borrow its prefix.
        assert_eq!(out.warm_cells, 3);
        assert_eq!(
            (out.windows[0].host_start, out.windows[0].host_end),
            (19_200, 33_600)
        );
        assert_eq!(
            (out.windows[0].source_start, out.windows[0].source_end),
            (19_330, 33_730)
        );
        kirin_hypha_ref_board_v1_drop(h);
    }
}
