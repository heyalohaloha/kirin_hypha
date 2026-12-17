# Screen language and keys

The screen is in English or Japanese, chosen under MENU → Display → Language. Keys work while the
Hypha window has focus; press F for the list of keys that work now. Keys Hypha does not use go to
the DAW.

[Back to the README](../../README.md#the-full-manual)

## Screen language

Hypha's screen is in English or Japanese. **MENU → Display → Language** chooses **English** or
**日本語**; until a choice is made, Hypha follows the system's display language. The choice is saved
for every PRE and POST, and open editors switch at once. In Japanese, what explains or reports is
Japanese: status lines, notices, hover help, menus, guidance and dialog text. Measurement labels,
abbreviations, legends, units and values (LEVEL, LUFS, TP, POST / Δ, MARK) stay as written, so the
layout and the measurement vocabulary are the same in both languages. Action labels are translated,
except Blind's **REVEAL** and **END**, which read the same in both. Names you give stay as written. The language changes
only what is drawn; plug-in names shown by the host, Record, `plugin_data`, the data exchanged with
Kirin OS, and every measurement stay the same.

A control that cannot be used now is greyed. Clicking it, or pressing its key, shows why on the
notice line and what makes it usable, for example **Choose the PRE first**. A greyed menu item has
its reason on the line under it. In both TRACK and 2MIX, TIME cycles through **HISTORY / RUN / SHARP / LIVE**.

## Meter finish

**MENU → Display → Meter finish** offers **Glass (Hypha)** (the default) and **Ivory (Kirin OS)**,
even when the needle meter is not visible. The finish is shared by the open Hypha windows. It
does not change readings, audio, the DAW project, or saved measurement images. If Hypha cannot
save the preference, the change lasts only for this session.

## Quick comparison in POST

1. Put PRE before the processing and POST after it; select that PRE in POST.
2. Use 2MIX for the full mix or TRACK for one track. Read a difference only after the comparison is established.
3. MEASURE → SOUND listens to the music as it plays. For AUTO or SIGNAL use a separate, empty measurement track and stop DAW playback first.
4. LISTEN and MATCH change audition levels, not the measurement. Before an export, end the comparison or use RETURN; confirm that POST is back at its normal level.

## MEASURE in POST

Play the song and open **MEASURE**. **SOUND** shows the current POST loudness.
To compare, put a stereo PRE on the track feeding the stereo POST and select that PRE at the top
right if needed. Once both readings cover the same 400 ms, the screen also shows PRE and the
difference in LU. After resuming playback, wait for a fresh POST reading before comparing. If you
need to change an existing connection, stop playback first.

In **SOUND**, wait for **Save result** to appear. If the window is narrow, look under
**MENU → Save result**. To check the measurement time first, stop playback and keep SOUND open
with the same PRE selected. Choose **Save result** and save to a new **.hyphameasure** file
(which contains JSON). If you see **Cannot save this reading**, wait for a valid comparison.
The time appears beside the button only when there is room.
The file contains the three values for that 400 ms window, not the six-second graph or the
audio. Hypha waits for you to choose where to save each result. After a complete save, choose
**Open in Kirin OS**. If it does not appear or does not open, in Kirin OS go to
**Lens → Hypha → Open MEASURE result** and select the saved file.


### AUTO and SIGNAL

Stop DAW playback before starting a measurement. In POST, open **MEASURE** and select the PRE
that feeds it. For **AUTO**, choose **AUTO MEASURE** when it is ready. When Hypha asks for confirmation,
the button label can change to **Start measurement** or, for example, **Check -60 dBFS**.
Check the level shown at each stage and make sure the master meter is silent before pressing it.
In Logic Pro, AUTO and SIGNAL need macOS 14.2 or later. On an older macOS, when Hypha reaches the
buffer check, **MEASURE** names the OS instead of asking you to change the buffer size.

You can read the results as they appear. **NOT MEASURED**, **BELOW FLOOR**, **OUT OF RANGE**,
or **UNSETTLED** means there is no confirmed value for that item. AUTO continues with the next
eligible item. You can resume playback after AUTO finishes without losing its results.
The time to finish depends on what the signal does and whether AUTO adds measurements.

When **Save result** is available for AUTO, it saves a **.hyphameasure** file (JSON)
and a CSV with the same base name. **JSON saved. CSV could not be saved.** means only the
JSON was written; **Open in Kirin OS** does not appear then, so use the Lens route above. After a
complete save, use **Open in Kirin OS** or the Lens route above.

For **SIGNAL**, choose a **PLAN**. **WAVE** and **Hz** offer only choices that work with the current
plan and sample rate. If there is nothing to choose, the field shows the current value without
opening a menu. A previously measured, locked plan keeps its original settings. When ready, use
**REMEASURE** or choose **Start SIGNAL measurement** from **MENU**. A confirmation button may
show a level, for example **Check -60 dBFS**. Check the level shown at each stage before pressing it.

If you use **Stop** during a test tone, POST may show **TAIL ACTIVE** while its output is still
muted. With the monitoring level set safely, resume playback. Wait for the measured delay plus
one second, or three seconds if there is no delay measurement. When the signal has gone quiet,
choose **Release SIGNAL output after quiet** from **MENU**. The wait is counted while the host
processes audio, not while it is idle.


## Keys

Click the Hypha window and its keys work there. Hover a control to see its key, or press **F**
(**MENU > KEYS**) for the list of what works now. A key Hypha does not use goes back to the DAW, and so
do Space, the numeric keypad and anything held with Cmd, Ctrl or Alt. Some DAWs, including Logic Pro,
take letter keys first. Click the Hypha window before pressing a key; if it still does not work, use
the on-screen buttons to do the same thing instead.

| Keys | Does |
|---|---|
| Shift+1 to Shift+5 | LEVEL, TIME, FREQ, SPACE, REFERENCE |
| 5 | MEASURE (POST) |
| Q, W, E | LISTEN, A/B (asks for PRE2 and the placement first), BLIND (Version Blind in REF) |
| 1, 2 | PRE and POST in LISTEN, A and B in A/B, SOURCE 1 and 2 in BLIND |
| 1, 2, 3, 4 | A, B, C and V in REF |
| G, Shift+G | MATCH, the MATCH / AUTO choice |
| T, Shift+T | END, RETURN |
| Shift+E | REVEAL |
| A / D, Shift+A / D | Song, Version in REF |
| X / C, Shift+X / C | TIME page or REF tab, Cue in REF |
| Shift+Q / W | Reference set or CHECK SET in REF |
| Z, Shift+Z | Absolute reading, Δ |
| V, Shift+F, Shift+V | Hybrid VU, TP / Clip CLEAR, RESET (asks first) |
| Tab, Return, Esc | Next control, press it, close the list |

While BLIND is on in POST, the letter and number keys work only for BLIND (1, 2, Shift+E, T) and
**F** for the list; other assigned shortcuts show "End Blind Compare first".

Approving a level change and selecting the pair have no key of their own: Tab reaches them.
