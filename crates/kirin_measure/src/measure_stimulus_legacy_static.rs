// Included by measure_stimulus_segments.rs.
/// Resolve a legacy 1-second STATIC replay only. Its exact digest/length
/// still have to match the original before it can reach the ordinary stage.
pub fn resolve_legacy_static_for_layout(
    level: i16,
    rate_hz: u32,
    recipe_id: NonZeroU64,
    seed: u64,
    ceiling_dbfs: f64,
    mono: bool,
) -> Result<ResolvedCell, ProbeError> {
    resolve_static_layout(
        Cell::Static(level),
        rate_hz,
        recipe_id,
        seed,
        ceiling_dbfs,
        mono,
        true,
    )
}
