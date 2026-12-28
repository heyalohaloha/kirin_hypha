# Check the numbers with sound

Use an empty test project only, low monitoring volume, and a 48 kHz, 24-bit stereo source. Generate eight synthetic files in a new directory with `node scripts/make_check_signals.mjs NEW_DIRECTORY`. The manifest hashes are repeatable for identical inputs in the same environment.

1. Place one file at a time on a stereo track. Fader 0 dB, balance centred, no mono conversion, no SRC, no master normalisation or limiter.
2. Insert Hypha PRE, no processing, then POST on the same stereo track. Compare only when receipt and corresponding observations are verified. End other audition/APP comparisons first and return to DAW audio.
3. Reset Meter Session before each test; play the 8/12 s files once from the start and read M/S just before the end. For the 300 ms test, avoid adding any audio after the end: when exactly those samples enter a fresh session, I stays unmeasured, and M and S are the values in the table, with the part of each window not yet played counted as silence. Do not compare them if the DAW supplies additional silence or looping.
4. Read I/M/S/TP in LEVEL (CREST with TRACK selected), CORR in SPACE, and the harmonic in the relevant stopped SIGNAL/AUTO result. Do not mix left-only or opposite polarity to mono. Unmeasured is not zero.

The table gives **independent calculated values**. End M/S use 400 ms/3 s. I uses 400 ms windows, 75% overlap, –70 LUFS absolute and –10 LU relative gates. TP uses an independent 32× interpolation estimate. Crest is whole-file, not always Hypha's 400 ms window: directly check the steady 1 kHz 3.01 dB crest, not the whole-file values for the two-step, ramped and pink signals. Suggested cross-check tolerances are ±0.1 LU for I/M/S, ±0.2 dB for TP (distinguish −6.0 dBTP ideal 12 kHz from −9.01 dBFS sampled), ±0.1 dB for crest, ±0.01 for correlation, ±0.1 dB for H2. These are check tolerances, not a claim of full [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf) compliance.

| File | I (LUFS) | M end (LUFS) | S end (LUFS) | sample (dBFS) | TP (dBTP) | whole-file crest (dB) | correlation | H2 (dBc) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 01_sine_minus18.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | 1.00 | — |
| 02_pink_minus20_LUFS.wav | -20.00 | -20.07 | -20.00 | -10.65 | -10.65 | 13.09 | 1.00 | — |
| 03_two_levels_gate.wav | -18.16 | -59.99 | -59.99 | -18.00 | -18.00 | 6.02 | 1.00 | — |
| 04_between_samples.wav | -2.67 | -3.44 | -2.75 | -9.01 | -6.00 | 0.07 | 1.00 | — |
| 05_left_only.wav | -21.00 | -21.00 | -21.00 | -18.00 | -18.00 | 6.02 | — | — |
| 06_opposite_polarity.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | -1.00 | — |
| 07_short_300ms.wav | — | -19.24 | -27.99 | -18.00 | -18.00 | 3.01 | 1.00 | — |
| 08_second_harmonic_minus40.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | 1.00 | -40.00 |


## Stopped measurement: three calculated examples, not measured DAW results
Insert the DAW's built-in gain/EQ between PRE and POST and assess only when the stopped measurement obtains both corresponding observations.
|Processing|Expected 1 kHz gain|
|---|---:|
|Gain 0 dB|0.00 dB|
|Gain −6 dB|−6.00 dB|
|Bell EQ centred at 1 kHz, +3 dB, steady LTI|+3.00 dB|
A check tolerance is ±0.1 dB. Verify actual EQ settings, centre, latency, gain compensation and signal qualification. Native results are unverified.

## If a number differs
Check pan law, track/clip gain at unity, mono/stereo interleave and unchanged 48 kHz sample rate. Then verify the PRE/POST routing and corresponding observation, and whether the DAW processes while stopped. Settings differ by DAW version and project; check the actual configuration.

|DAW|Official reference|What to verify (installed settings not verified)|
|---|---|---|
| Logic Pro | [Audio project settings](https://support.apple.com/en-is/guide/logicpro/lgcp4f230784/mac), [pan/balance](https://support.apple.com/en-au/guide/logicpro/lgcpeea2e44c/10.7/mac/11.0) | Project pan law; mono pan and stereo balance are different. |
| REAPER | [User guide](https://dlx.reaper.fm/userguide/html/) | Advanced project settings/track override; stereo balance/mono pan and master mono mode. |
| Cubase | [Project Setup](https://www.steinberg.help/r/cubase-le/15.0/en/cubase_nuendo/topics/project_handling/project_handling_project_setup_dialog_r.html?contentId=z_oTJbGZMAIPgV7PfbA4sw), [Stereo Combined Panner](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/mixconsole/mixconsole_stereo_combined_panner_c.html?contentId=7d890BkiHhy5p3ttor3a9A) | Stereo Pan Law and linked L/R panner; summed mono is not unchanged stereo. |
| Pro Tools | [Stereo Pan Depth](https://apps.avid.com/ProToolsHelp/version2024.10/enu/Content/Pro%20Tools%20Reference%20Guide/Part9_Mixing/Stereo_Pan_Depth.htm), [Audio I/O Paths](https://apps.avid.com/ProToolsHelp/versioncurrent/enu/Content/Pro%20Tools%20Reference%20Guide/Part9_Mixing/Audio_Input_and_Output_Paths.htm) | Session pan depth; verify stereo track and bus width. |
| Studio One | [PreSonus mono/stereo track guide](https://support.presonus.com/hc/en-us/articles/210045973-Why-do-I-only-hear-the-signal-I-m-recording-in-the-left-or-right-speaker) | Mono/stereo routing documented; pan law of installed version unverified. |
| Sonar | [Configuring panning laws](https://legacy.cakewalk.com/Documentation?help=Playback.27.html&language=3&product=SONAR), [Mono/stereo status](https://legacy.cakewalk.com/Documentation?help=Playback.19.html&language=3&product=SONAR) | Stereo Panning Law preference; track interleave determines plug-in input. |
