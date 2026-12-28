# Watch v2 sender integration checkpoint — measured separately from host readiness

- Hypha fixed source: v33z21 00d877aff. Kirin OS actual parser: 37766bca48.
- Good old .vu.json remains emitted by fast_vu_worker.rs. This test-only seam
  is for the same non-RT worker when a fresh, same-owner v2 route is qualified.
  Do not call it from the audio callback or create a second unbound writer.
- Pass the exact block at 16384 or 32768 plus genuinely independent,
  current, same-session host-presented receipt. A valid bound v2 route that
  loses its receipt can fence via later-generation waiting. A 4096, 8192,
  or unresolved v1-only route emits no .vu2 file.
- OS 37766bca48 hyphaFastVu.cjs:226–267 can select the v2 route on initial
  waiting. watchRuntime253.cjs:312–334 can suppress v1 once selected.
  Do not activate write-any-waiting. For a live large-to-small buffer
  change, qualify a scoped renegotiation/rebind first; do not change the
  established owner/session or extend v1 JSON only to escape this condition.
- Candidate follow-up (v33z63 and v33z71): the audio callback now forwards 49
  checkpoints and a distinct end sample from 16384- or 32768-frame blocks to the existing Watch worker. It does
  not submit I/O from the callback. Fractional milliseconds round up when
  checking the age of evidence, so more than 75 ms never passes that limit.
  These source changes do not add a verified host witness or replace v1.
- At the original checkpoint no wrapper exposes a verified independently presented
  audio frame. AU project timestamp, VST3 continuous-time block scheduling,
  AAX playback engine/transport, output presentation latency and local
  wall time do not constitute that proof. At v33z79 no verified source for an independent host presentation position has been established. A future adapter must separately
  prove channel/rate, exact endpoint/route, epoch, stop/seek, and low-buffer fallback.
- Test mode: run the selected Rust contract tests with
  HYPHA_VU_V2_ISOLATED_FIXTURE_OUTPUT set to a new local file; then
  node scripts/check_isolated_watch_vu_v2_cross_reader.cjs <fixture-json> <path-to-fixed-OS-hyphaFastVu.cjs>.
  The 16 ms clock trace is deliberately synthetic. It proves reader/writer
  interoperability and expiry only, not native host cadence or sound-to-display delay.
