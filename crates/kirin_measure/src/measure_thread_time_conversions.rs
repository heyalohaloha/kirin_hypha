fn native_frames_to_48k(frames: u64, sample_rate: u32) -> u64 {
    if sample_rate == 0 {
        return 0;
    }
    frames.saturating_mul(ENGINE_SR as u64) / sample_rate as u64
}

fn t_ms_to_48k_frames(t_ms: u64) -> u64 {
    t_ms.saturating_mul(ENGINE_SR as u64) / 1_000
}

fn t_ms_to_native_frames(t_ms: u64, sample_rate: u32) -> u64 {
    t_ms.saturating_mul(sample_rate as u64) / 1_000
}
