# Hypha EBU R128 dependency provenance

Base: `ebur128` 0.1.10, upstream commit `0052abf06d8844f0972657c71e327d7eeee8967c`.
Source: <https://github.com/sdroege/ebur128/tree/0.1.10>.
Published crate SHA-256: `e227cc62d64d6fe01abbef48134b9c1f17d470cef1e7a56337ad05b1f81df7f9`.
License: MIT; upstream notices and LICENSE are retained.

The initial import preserves the 34 published source, manifest, license, documentation,
benchmark, example, and test files byte for byte. Registry metadata and the upstream lockfiles
are omitted; Hypha's workspace lockfile controls the product dependency resolution.
The dependency is imported before the performance change so the local delta is auditable.

The local extension caches raw sums of squared filtered samples in 128-frame/channel tiles
for explicit M/S queries. Touched tiles are recomputed after the original filter writes;
queries combine complete tiles and scalar edges. No running-total subtraction is used.
The input filter, integrated/LRA history insertion, channel weighting and observation
cadence are unchanged. True-peak factor selection is separately modified as described below. Reset clears the cache; reconfiguration rebuilds it.
The original scalar query remains an oracle. Cache readout is opt-in, with scalar fallback.
Local tests cover ring wrap, silence after loud and quiet input, partial blocks, seven sample
rates (including non-round rates), mono/stereo, reset, channel maps and reconfiguration.
The repository S-1 WAV comparison checks M/S within 1e-9 LU and unchanged I/LRA/TP bits.
The standalone manifest has its own empty workspace only to run upstream unit tests; Hypha's
root patch and lockfile govern product builds. The standalone lockfile and target are ignored.
Do not attribute Hypha's local extension to an upstream release or claim upstream certification.

A second opt-in extension keeps unquantized integrated and LRA energies in AVL trees.
It is enabled only for an empty measurement session, alongside the original histories.
Integrated gating uses the canonical insertion-order ungated sum; suffix sums and LRA
percentile lookups use the original raw energies without histogram quantization.
Normal queries are logarithmic in the number of retained energies; additional cache memory
grows with that history. A conservative summation roundoff bound detects ambiguous LRA
relative-gate membership and falls back to the original scalar calculation. The fallback is
cached until that energy history changes, preserving quantiles at floating-point boundaries.
An ambiguous first query after new LRA energy may still scan/sort the canonical history;
subsequent queries of that unchanged history reuse the result. Reset clears the trees; parameter/window changes preserve their matching canonical energy
histories. A bounded-history change disables the cache. Past the shared node budget (about
55 minutes of one song) the trees are released; the LRA energies then stay in one ascending
list, 8 bytes each, and the original scalar arithmetic runs on it, so the result has the same
bits without copying and sorting the whole history every 100 ms. Existing scalar
`loudness_global`, `loudness_range`, and canonical Record finalization remain unchanged.
Tests compare the opt-in queries against those scalar methods, including moving relative
gates, percentile boundaries, silence, reset, reconfiguration and audio in 32-frame blocks.
The ignored optimized benchmark compares repeated queries over short and long histories.
Hypha uses this extension only in Session observation; it is a local fork addition, not an
upstream behavior or an EBU certification claim.

Hypha selects the existing four-phase, 48-coefficient True Peak interpolator for
all supported rates from 8 kHz through 192 kHz. Upstream ebur128 0.1.10 instead
selects 4x below 96 kHz, 2x below 192 kHz, and no interpolation from 192 kHz.
The local choice reduces rate-dependent peak under-reading in the audio band.
The 44.1, 48 and 88.2 kHz paths use exactly the original variant and coefficients.
No filter coefficients, state handling, accumulation, or loudness gate are changed;
rates above 192 kHz retain the original no-interpolation behavior.
The upstream result at those three rates must remain bit-identical; at 96, 176.4
and 192 kHz the independent truth comparison and upstream monotonic comparison
are distinct checks. This local policy is not an upstream feature or certification.

Hypha normalises the RLB numerator so that every sample rate has the 48 kHz pass-band
gain, as BS.1770 asks (`rlb_scale` in `src/filter.rs`, mirrored in `tests/c/filter.c`).
48 kHz is bit-identical to upstream. Other rates differ from upstream and from libebur128
by the removed rate-dependent gain (up to 0.033 dB at 192 kHz), so the optional `c-tests`
comparisons against the unmodified C library only hold at 48 kHz. The remaining shelf
difference from the 48 kHz response is at most 0.008 dB (20 Hz to 16 kHz).

Above 48 kHz Hypha drops everything above 24 kHz before the K weighting (`src/lowpass.rs`),
as ITU-R BS.1770-6 (approved 2026-12) Annex 1 Attachment 2 requires: that attachment asks
either to convert to 48 kHz or lower, or to low-pass as in Fig. 15 and to make the K weighting
at the higher rate. Hypha takes the second way. The low-pass is a Blackman-Harris windowed
sinc with 24 kHz cut-off and order round(300 x rate / 96000) made even; at 96 kHz these are the
301 taps of Attachment 3 Table 6 (kept unnormalised, as the table is, so its DC gain is
1.0000001). Only the loudness path is filtered: sample peak and True Peak read the original
samples, and 48 kHz and below have no low-pass and keep every bit. It delays the loudness path
by half the order (150 samples at 96 kHz, about 1.56 ms). The delay is the same for every
meter at that rate (PRE and POST alike); only the first window of a stream is short by it
(-0.017 dB on the first 400 ms window). Coefficients and histories are allocated with the
filter, `reset`, `cut_preserving_measurements` and `change_parameters` clear them, and block
boundaries do not change any bit. Meters whose loudness is never read call
`drop_loudness_lowpass`. The upstream c-tests call it too, since libebur128 has no low-pass.
The tests are in `crates/kirin_measure/tests/bs1770_lowpass.rs`.
Hypha's PSR delays its True Peak window by the same frame count
(`crates/kirin_measure/src/psr_window.rs`). The workspace builds this crate with `opt-level = 3`
in dev and test builds too.
The delayed tail is not flushed at the end of a stream: BS.1770 drops a final incomplete gating
block anyway, so the last `order / 2` frames stay out of the loudness readings.

`use_kirin_os_hop_formula` switches one meter back to upstream's numerator and no low-pass. The
Reference comparison bins use it because Kirin OS's stored hop values are made that way; remove
the switch when Kirin OS adopts the current formula.

The gate energies (400 ms for the integrated loudness, 3 s for the range) are the sums of
`Filter::calc_gating_block` with the same additions in the same order, so every bit is kept
(`src/gating_sums.rs`). The 3 s window is the whole buffer summed in buffer order, so the running
sums before the newest 100 ms are still valid and the summation continues from there; two channels
are summed side by side. The plain summation stays as the oracle in `src/gating_sums_tests.rs`. The
128-frame tiles of the M/S queries are summed when they are complete or read, not at every callback.
