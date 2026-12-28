// Included by measure_stimulus_program.rs.
#[cfg(test)]
mod auto_static_duration_tests {
    use super::*;
    use crate::measure_auto_inventory::session::Cell;

    #[test]
    fn static_dwell_uses_the_same_level_threshold_for_fixed_added_and_legacy_points() {
        for rate in [44_100, 48_000] {
            let id = NonZeroU64::MIN;
            let resolve = |cell| resolve_cell_for_layout(cell, rate, id, 1, 0., false).unwrap();
            for (level, seconds) in [
                (-1800, 1),
                (-1550, 1),
                (-1501, 1),
                (-1500, 2),
                (-1450, 2),
                (0, 2),
            ] {
                let current = resolve(Cell::Static(level));
                let old = resolve_legacy_static_for_layout(level, rate, id, 1, 0., false).unwrap();
                assert_eq!(current.recipe.frames.get(), seconds * u64::from(rate));
                assert_eq!(old.recipe.frames.get(), u64::from(rate));
                assert_eq!(
                    current.recipe.program_digest == old.recipe.program_digest,
                    seconds == 1
                );
            }
            assert_eq!(
                resolve(Cell::Gain(14, -1500)).recipe.frames.get(),
                u64::from(rate)
            );
            assert_eq!(
                resolve(Cell::HistoryStatic(-1500)).recipe.frames.get(),
                3 * u64::from(rate)
            );
        }
    }

    #[test]
    fn saved_and_continued_static_windows_rebuild_their_own_recipe() {
        let rate = 48_000;
        let seed = 44;
        let id = NonZeroU64::MIN;
        let quiet =
            resolve_cell_for_layout(Cell::Static(-1550), rate, id, seed, 0., false).unwrap();
        let older = resolve_legacy_static_for_layout(-1500, rate, id, seed, 0., false).unwrap();
        let loud = resolve_cell_for_layout(Cell::Static(-1500), rate, id, seed, 0., false).unwrap();
        // A continued list can have kept a one-second recipe. A new take from
        // the same nominal level does not become that saved take.
        for (level, recipe) in [
            (-1550, quiet.recipe),
            (-1500, older.recipe),
            (-1500, loud.recipe),
        ] {
            let rebuilt = if recipe.frames.get() == u64::from(rate) {
                resolve_legacy_static_for_layout(level, rate, id, seed, 0., false)
            } else {
                resolve_cell_for_layout(Cell::Static(level), rate, id, seed, 0., false)
            }
            .unwrap();
            assert_eq!(rebuilt.recipe.frames, recipe.frames);
            assert_eq!(rebuilt.recipe.program_digest, recipe.program_digest);
        }
        assert_ne!(
            resolve_legacy_static_for_layout(-1500, rate, id, seed, 0., false)
                .unwrap()
                .recipe
                .program_digest,
            resolve_cell_for_layout(Cell::Static(-1500), rate, id, seed, 0., false)
                .unwrap()
                .recipe
                .program_digest,
        );
    }
}
