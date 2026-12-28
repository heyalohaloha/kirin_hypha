# Hypha 1.1.60: proposed fixes for the Record format-handoff boundary (N886)

Review base 66a946a87ece953252f91fc5b8cff666134028ea and frozen
candidate 40f39d805565d9ca90f770ff6ad484e77cc99813. No existing runtime,
release, host settings or admission rules change in this proposal.
AGENTS.md:82–89,94–109,158–176 distinguishes bit-identical zero-latency A,
an explicit audition, and isolation of Audio, Measure and I/O.

## F1: the timer still makes the DAW callback wait

This is an existing path carried into the candidate, not a claimed new measured glitch.
- After Record releases, PluginProcessorService.cpp:380 calls
  PluginProcessorFormat.cpp:197–230. The candidate rechecks that the user-owned
  Record is no longer active. It already removes **playback-ingress** shutdown from
  the timer's callback-lock region; do not undo that improvement.
- The same region still contains engine prepare at :230, interleave/precision
  scratch work at :57–61, the handle mutex at :70 and destroy/create at :138–142.
  The destructor joins watchdog, spectrum and optional Attack workers
  (kirin_hypha_ffi/src/lib.rs:1363–1411). The watchdog may be waiting for normal
  Measure/I/O teardown. This is not a bounded callback-side pointer publication.
- The pinned JUCE submodule (4f43011b96eb0636104cb3e433894cda98243626)
  takes this same lock in AU_1.mm:2097–2113, VST3.cpp:3684–3708 and
  AAX.cpp:1394–1403. The timing risk exists even if the next returned A buffer
  is unchanged. Do not infer an elapsed deadline miss, dropped audio or a lost
  recording in any DAW from source alone.
- Do not remove just the lock, use suspend/mute, skip Record finalization, grow
  wait limits or change a host setting. The B-961/B-964 history documents why
  allowing an unpinned callback to use rebuilt scratch/handle is unsafe.

### Required implementation shape before changing the production lifecycle

1. Control owns one newest requested native generation and existing user-owned
   Record end. It stages replacement scratch/routing/engine fully off-callback
   under a pending generation, without renewing Watch/file identities or starting
   comparisons. Never stage a new capture into the old Record. Suppress old-format
   ingest, not A output, if the host format and published generation do not match.
2. Publication carries format, scratch and engine in one lifetime-owning object.
   At callback entry pin one generation for the whole callback. A nonblocking
   missing-read case advances no measurement and returns the unchanged A. Count
   readers with the existing publication pattern or a scoped typed derivative;
   no shared_ptr last release, worker joins, waits or I/O on the callback. Ensure
   the message-side publication is never made by taking a DAW callback fence
   around fallible preparation or destruction. Require a same-request generation
   check and keep previous **valid** generation until publication can commit.
3. Move displaced owners to a deferred queue. The non-RT owner may retire only
   after callback readers have left, the appropriate old Record seal has resolved
   from the I/O/Measure route, and duplicate writes from two runtimes are excluded.
   An incompatible newer host request supersedes, never appends, another
   unpublished request. A paused/absent callback is not an acknowledgment. Keep
   existing transfer, role, format, power/bypass, and exact timing rules.
4. Validate ordinary A with both matched 32/64-bit buffers, including sign of
   zero/native values and position 0-sample alignment, on the **same candidate**.
   Inject a stalled old runtime, stale pending generation, an in-flight reader,
   activity during close/readback and a rejected candidate. While blocked,
   callbacks must return their unchanged A and legitimate Record data must still
   drain exactly once. Trace PCM sample count, clipped bounds, latched start,
   frame ordinal, artifact seal/mark ACK and relevant host callback deadlines.
   A green single-thread function-call test is not a host-wrapper timing pass.

A production generation swap is intentionally not included in the small patch:
the shared raw handle, mutable scratch, host native lifecycle, Record close,
Watch identity and editor readers must be migrated together. The included
model distinguishes the old blocking sharing of one mutex and the proposed
nonblocking publication; it is not a substitute for that migration.

## F2: malformed nonempty PCM and true heartbeat are distinct

Candidate pcm_push_ffi.rs:23–38 already validates conversion bounds but maps
nonempty null/zero-channel input to the true empty heartbeat branch. Ordinary
JUCE calls supply either a prepared nonempty buffer or explicitly zero frames.
The smallest defensive fix rejects the malformed nonempty descriptor before
the transaction and invalidates staging instead of publishing a keepalive.
A true zero-frame keepalive keeps the existing behavior. This changes no
canonical samples, thresholds, device rules, channel layouts, or storage format.

## F3: held-format capture loss must be visible honestly

The held-format path preserves transparent A and refuses the wrong format
(ProcessorAudioCallback.h:266–306,324–345). When a rendered Record window is
staged with nonzero frames but only the heartbeat is dispatched, the Rust
descriptor is rejected at unchanged zero-length accounting
(audio_push_transaction.rs:100–120; lib.rs:961–985). The rejected interval
does not appear as a positive drop from that path; other diagnostics or the
export path may mark the final document incomplete. No old export was rewritten
and no final artifact is claimed complete or corrupted.

Follow the new lifecycle's capture refusal with a separate per-Record,
per-generation **format-hold gap** instead of labelling it as oversize or
ring overflow. Count a skipped eligible native window once, never feed virtual
zero PCM or change PRE/POST values. The Record writer can make the gap visible
on the proper generation at the existing close, independent of the drain-seal
diagnostic. Exercise an incompatible format with and without callbacks, then
recovery after explicit Stop, and assert there is neither contamination nor
double-counting. Keep this as a recommended follow-up, not a new runtime rule.
