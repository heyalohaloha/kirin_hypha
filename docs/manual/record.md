# Record mode and Kirin OS

Kirin Hypha 1.1.60 does not start new **Keep** or **All Keep** sessions. This does not change
saved records, DAW recording or real-time measurement. Without Kirin OS, Watch and local
PRE/POST Blind Compare still work.

[Back to the README](../../README.md#the-full-manual)

## Record mode (Kirin OS required)

In earlier versions, **Keep** started a session record. If an earlier version is still
running a session, use **STOP** in the footer or **MENU → Stop selected pair** to end it and
write the record. A 1.1.59 POST paired with a 1.1.60 PRE returns after about three seconds when
you press Keep; pressing it again does not start a session.

The following describes records made with Keep in earlier versions.

Integrated Loudness and session-maximum True Peak accumulate across DAW transport stops while the
same Keep remains active. If the DAW loops during Keep, the Keep continues: the record's timeline
holds the first continuous pass, and later passes count toward the Keep summary (Integrated, LRA,
Max TP and PLR) and the live display. During an offline bounce/export, POST auto-runs the same
cleanup as **Stop** when the host reports that offline processing has ended. If a host does not
emit that offline-end edge, Keep remains armed until manual **Stop** or the idle auto-stop
backstop after 10 minutes without Active signal.

During Keep, intermediate I/LRA readouts reuse an exact-energy cache with a bounded auxiliary
node budget. This avoids rescanning the complete recording after every small input block.
Stopping Keep still drains the input and uses the original canonical finalization for the saved
Record; True Peak and the measured time range retain their original definitions.

After Stop, the final Record display remains visible until the next playback produces its first
newly computed Watch result; that result returns the grid to Watch without showing stale Watch data
in between. Multiple pairs record independently.

Saved `.kirin` records and their `plugin_data` JSON remain available as files. Kirin OS 1.8.0
does not display earlier Keep records in Drop Result. To record measurements to a song's Version
in Kirin OS, use **Lens → Hypha** and select the action to record to that Version.

If measurement samples are ever dropped during a recording (for example, on a buffer overflow), the dropped-sample count and an integrity flag are written into the session data. Incomplete measurement is recorded as incomplete, never presented as complete.

## Kirin OS ecosystem

Existing `.kirin` files may contain structured `plugin_data` and C2PA provenance alongside the audio.

Hypha itself remains **standalone and free** — Kirin OS is not required to use Watch mode or local
PRE/POST Blind Compare.

Kirin OS is available now. More at [kirinmastering.com](https://kirinmastering.com).
