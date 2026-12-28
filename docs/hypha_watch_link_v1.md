# Hypha local display link, version 1

Hypha can add a small, optional display projection to its existing local Watch JSON. It uses the existing writer and location. The extension does not change audio, playback, pairing, Record, or a saved DAW project. Display following is a choice made by the receiving application; an absent choice means independent displays. On Mac, Hypha accepts an optional request from Kirin OS to change the page in the addressed editor window only, when the user turns on the setting and the existing Kirin OS entitlement is valid. It is off by default. The boundary is the same Mac and operating-system user, not the identity of an application within that user account: enabling this setting allows eligible local requests from applications run as that user. It does not accept audio, pairing, Record, save, or other-window actions.

The existing Watch v2 fields retain the same bytes. The optional `link` envelope contains `version`, `seq`, `caps`, `accepts`, `ack`, `hold`, and `omitted`. Capabilities identify supported facets and their versions, not which values happen to be present. A reader can ignore unfamiliar facets, versions, or values without discarding neighbouring facets.

- `meter_display/1` describes the existing VU observation. Per-channel values and its non-audio observation time do not advance the link revision. An unknown meter value does not cause editor closure.
- `view/1` carries a small, enumerated display mode, not the contents of that view. Its `cause` distinguishes a local user action, host observation, and restoration. A receiver should not follow restorations.
- `focus/1` describes the most recently interacted-with live window. It distinguishes opening from a press or key event. Hover does not count. Closing every window leaves the monitor running. `editor_opened_at_ms` remains an alias for the selected window's opening time.

`link.seq` orders facts for a given `watch_owner_id`; use the sequence, not the clock, to reject late or repeated facts. A new writer starts at one. During BLIND, `hold:"blind"` means keep the receiver's last shape; it is not closure. `omitted` identifies facets dropped for size, not facts that became empty. When the existing v2 text alone exceeds the total limit, or the required `link` envelope does not fit beside it, Hypha writes v2 only. Read such a snapshot as "not supported", never as the release of an earlier hold; after five seconds without an envelope an earlier hold is unknown. Pages, titles from normal data, and unknown view values must never be used as identities or destinations.

This is local display metadata, not a general control API. There is no network listener, data transfer, or permission change here. Track labels are withheld where an existing same-user local output boundary has not been established.

## Related files are not interchangeable

The Watch snapshot's optional `link` envelope, the fast-VU sidecars, exported
MEASURE results and saved recordings are separate contracts:

- The small fast-VU file is `<owner>.vu.json` (v1, at most 1024 bytes). The
  optional `<owner>.vu2.json` file (v2, at most 4096 bytes) does not replace
  it. It carries 49 measured positions plus a separately measured endpoint
  only when supported by current host presentation evidence. Without that
  evidence do not report an available v2 measurement or infer a position from
  wall time. The v1 route remains independent.
- Use Kirin OS's **Open MEASURE result** for exported `.hyphameasure` files.
  SOUND and SIGNAL use v1 results, and AUTO uses v2; AUTO's companion CSV is
  not an input to this viewer. Saved JSON uses UTF-8, numeric decimal points,
  and measurement time in Unix milliseconds; the receiving display can format
  these for its locale without changing the saved value. The fixed AUTO CSV
  uses commas as separators, decimal points and CRLF, regardless of OS locale.
  A spreadsheet importing it under a decimal-comma locale may need explicit
  comma-delimited, decimal-point import settings. For SOUND, PRE and POST are LUFS-M readings
  over the same 400 ms, and Delta is POST minus PRE in LU. A saved result or
  allocated path is not evidence that a particular DAW loaded the candidate.
- Existing `.kirin` and associated recording `plugin_data` are recorded
  artifacts, not Watch packets or MEASURE results. Do not treat a pending or
  incomplete artifact as a successful Kirin OS import. This describes older
  saved records, not a new recording control in Hypha. Existing records and
  DAW recording are unchanged.

None of these file contracts, independently, establishes same-device or
cross-device roundtrip, live APP receive, or sound-to-display latency.

## MEASURE result-file contract

The .hyphameasure extension identifies the viewer entry. Dispatch on the actual
JSON discriminator, not the extension alone or the display name:

| Result | Discriminator | Normal reader | Missing value |
| --- | --- | --- | --- |
| SOUND/SIGNAL v1 | numeric `schema_version: 1` and `source` | Kirin OS Open MEASURE result / v1 | non-measured metrics such as `not_measured` carry `null`; not zero |
| AUTO v2 | string `schema: "hypha.auto.v2"` | same result entry / AUTO decoder | nullable metric/bin values and reason/state remain separate from numeric zero |
| AUTO CSV | fixed header below | spreadsheet; not a Lens result input | empty fields; an unsampled plan row uses `not_measured` |

### SOUND and SIGNAL (v1)

The v1 top-level keys are `schema_version, hypha_version, os, wrapper,
measured_at_unix_ms, daw, sample_rate_hz, buffer_frames, project_hash,
pre_instance_id, post_instance_id, pair_name, source, condition_name, plan,
results, judgment`. Names and timestamps describe the saved measurement;
they do not establish a loaded build or grant import/playback authority.
The OS viewer projects the measured time (not the save time), rate, and any
recognized DAW, wrapper and Hypha version. It does not expose project/pair
identifiers, host version, or buffer frames as a loaded-build proof. The
file's origin label is display-only. An unknown host can still be a valid
document; show no recognized origin instead of inferring a DAW.
For stopped SIGNAL v1 and AUTO v2, the stored device-buffer count is
`buffer_frames` (inside `context` for AUTO), in frames. The writer uses the
configured buffer, not the callback size. These two schemas do not identify
whether the host reported it or the user confirmed the DAW setting. Treat
that origin as unknown; neither a host name nor a frame count establishes
it. Do not add an unrecognized field to these strict schemas. Carrying this
distinction forward needs a versioned field bound to the measured run plus
a corresponding Kirin OS reader before any new file is emitted.
The plan uses Hz, dBFS and sample/frame lengths; an optional sync prefix is
outside the analyzed body. A result carries id, unit, value, basis, spread,
state and, when recorded, evidence or a curve; a missing point is not an
instruction to interpolate or replace a previous result.

The normal 400 ms SOUND export uses `pre_lufs_m` and `post_lufs_m` with
wire unit `LUFS` (displayed `LUFS-M`); `delta_lu` is in `LU` and equals
POST minus PRE. The same verified 400 ms is required for the three finite
values. A known legacy plan must not be relabeled as that normal SOUND plan.

### AUTO (v2) and CSV

AUTO JSON includes context, plan, completed and unavailable items, stopped
state, measurement date, pair/condition names, judgment, reports, states
and curves. Only preserved measurements may contribute numbers; an absent
PRE/POST value cannot be used to invent a difference. Curve axes identify
their units (Hz, ms, dBFS, samples, blocks or index); `level_cdbfs` is
centi-dBFS (divide by 100 for display in dBFS).
The companion CSV has 25 columns in this order:

```text
identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz,reason
```

User-supplied names and the complete conditions are in the .hyphameasure
JSON, not the CSV. If the CSV alone failed to write, keep the successfully
written .hyphameasure file. The result viewer does not accept the CSV as a
substitute for the JSON.

## Watch timing verification

A sender wake, a successful file replacement, a newly accepted receiver
sample and a painted needle are distinct. The bound sender targets 12 ms
while it has a live sample. When bound without one, the waiting target is
16 ms on Mac and 12 ms on Windows; a detached sender does not poll. Neither
the timer targets nor the existing freshness limits establish 30 Hz of new
visible samples or a 100 ms audio-to-needle interval.

A 48 kHz, 2048-frame callback arrives only about 23 times per second. An
end-only producer cannot provide 30 independent updates even if the display
draws at 60 Hz. A visible update at a separate measured position has to be
verified independently; repeated animation, old values after stop and
files with an unproven presentation clock do not count. Measure from one
known source event through its actual first rendered needle, separately
for each selected host, mode and receiving device.

## Fast VU sidecar contracts

- `<owner>.vu.json`: numeric `v: 1`, `owner, seq, sampled_at_ms, channels,
  ahead_seconds, position, velocity` and optional `batch`. Positions are
  calibrated linear values; velocities are those units per second. For mono,
  the right entries in top-level `position` and `velocity` are `null`,
  not zero. Optional batch fields are `origin_before_snapshot_us,
  age_at_projection_us, points`; in a compact batch mono right slots are
  zero padding, not a second meter. If the batch makes the file exceed
  1024 bytes, the writer tries the same v1 sample without the batch.
  `position` and the batch positions are never below zero: the needle model
  swings slightly under zero after a fall and only the exported copy is
  clamped. `velocity` keeps the model's signed value.
- `meter_display.program` in `post.json` and `pre.json`: an object with
  numeric `v: 1` and `lufs_m`, `lufs_s` (LUFS), `true_peak` (dBTP), `crest`
  and `psr` (dB), each a number with three decimals or `null` when that value
  is not available. They are the current values of the measurement the LEVEL
  page shows, captured with the observation that `sampled_at_ms` identifies;
  unlike the packet's `lufs_s` they do not start again at a loop or a seek.
  `program` is present only for mono and stereo, only while `meter_display`
  carries a timed VU observation, and never during BLIND. It is left out when
  the facet or the file would exceed its size limit. 5.1 has `surround_5_1`
  instead. A reader that finds no `program` must not reuse an earlier one.
- `<owner>.freq.json`: numeric `v: 1`, `owner, seq, sampled_at_ms,
  spectrum`, at most 2048 bytes. `spectrum` has exactly the shape and the
  encoding of `mix_display.spectrum` in `post.json`. It is written once per
  computed spectrum frame (at most 30 a second) by the same worker as the
  needle files, only while the FREQ facts of this row are shown and the
  spectrum is running; the same frame is never written twice. `sampled_at_ms`
  is the time of that frame. BLIND, a stopped or silent transport, offline
  render, another pair or format, a closed editor and a frame 250 ms old
  remove the file. `mix_display.spectrum` itself stays at five a second:
  a reader takes the newer `sampled_at_ms` of the two and must ignore a
  `freq.json` older than 300 ms.
- `<owner>.space.json`: numeric `v: 1`, `owner, seq, sampled_at_ms,
  space: {window_ms: 80, full, points}`, at most 3072 bytes. `points` is the
  Base64 of up to 1024 int8 pairs `(x, y)`, evenly spaced over the newest
  80 ms of accepted stereo input, oldest first, where `x = -(L-R)/2` and
  `y = (L+R)/2` are divided by `full` and multiplied by 127. `full` is the
  largest `|x|` or `|y|` of those points (1.0 is 0 dBFS and it may be
  larger). The file is written at most 20 times a second, and only while the
  reader on the same machine keeps the empty file `<owner>.space.ask` current
  (it touches it about once a second and deletes it when it stops looking).
  Hypha reads only that file's modification time, every 200 ms: at most 3 s
  old, or at most 2 s ahead. A link or anything but a plain file is absent.
  The plugin window and its page do not matter. Without a current ask no
  sample is kept. BLIND, a stopped or silent transport, offline render,
  mono or 5.1, another pair or format and a window 250 ms old remove the
  file.
- `<owner>.vu2.json`: numeric `v: 2`, `kind: "watch-vu-checkpoints"`,
  `owner, scope, seq, generation, state`. Scope is ordered as host
  PID, raw DAW session, instance and PRE/POST role. Ready adds `rate`,
  `channels`, `callback: [id, time_ms, first_frame, frames]`,
  `progress: ["host-presentation", observed_at_ms, presented_frame]`,
  `points` (49 measured tuples starting at frame offset 0), and the
  separate `end` tuple. A point is
  `[offset_frames, left, right, left_velocity, right_velocity]`;
  the end lacks an offset. Position is quantized in 1/10000 calibrated
  linear units; velocity is quantized in 1/100 of those units per second
  (divide the encoded velocity by 100). Mono v2 uses zero right position
  and velocity as padding, including at the end, not as a measured right
  channel. Ready requires current independent host-presentation evidence,
  the exact scope/generation/callback and 44.1/48/96 kHz at 16384/32768
  frames. The present generation is not a clock derived from wall time.
- A v2 contract `waiting` packet carries `observed_at_ms` and `reason`
  instead of points, end or ready progress. The normal writer withdraws
  its sidecar when evidence is missing. The writer's waiting state machine
  does not emit a same-generation waiting notice after ready. The separately
  inspected Kirin OS decoder can also accept `clock-unavailable` for the
  same generation as a defensive withdrawal; this is reader tolerance,
  not a producer state or permission to manufacture a sample. Expired,
  missing, wrong-owner or unmeasured values do not become fresh fast-VU
  values. Without an independent host presentation provider, neither
  the isolated contract nor configured cadence establishes actual display
  frequency, cross-product handoff or sound-to-display latency.
