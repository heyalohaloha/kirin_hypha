<div align="center">

# Kirin Hypha

### Louder, or better?

Hear what your processing really did — at the same loudness, with the names hidden if you like —
and see exactly what it changed. In normal measurement it never touches your signal.<br>
A free, open-source loudness meter and gain-matched A/B (before/after) comparison plug-in for macOS (AU · VST3) and Windows (VST3), with AAX Native where listed in the release. → [kirinmastering.com/hypha](https://kirinmastering.com/hypha)

</div>

![Kirin Hypha POST: the Hybrid VU with true-peak bars, clip lamps and the latest loudness, true peak and crest](docs/media/readme/vu.jpg)

<p align="center">
<a href="#download"><b>Download free for macOS and Windows</b></a> &nbsp;·&nbsp;
<a href="#start-in-under-a-minute"><b>Getting started</b></a> &nbsp;·&nbsp;
<a href="#what-you-can-do"><b>What you can do</b></a> &nbsp;·&nbsp;
<a href="#the-full-manual"><b>Manual</b></a> &nbsp;·&nbsp;
<a href="#building-from-source"><b>Build from source</b></a>
</p>

## At a glance

Kirin Hypha is a free, open-source metering plug-in in two parts, PRE and POST. PRE goes before
your processing chain and POST after it. POST shows its own readings or the difference from PRE
(Δ), and can play PRE and POST at matched loudness, also blind. Normal measurement is designed to leave the audio unchanged without added latency; actual verification is specific to each build and host.

| Fact | Value |
|---|---|
| Price | Free |
| License | GPLv3 ([LICENSE](LICENSE)); the source is this repository |
| Latest release | [Current public release](https://github.com/heyalohaloha/kirin_hypha/releases/latest) · [Changelog](CHANGELOG.md) |
| Download | macOS PKG and Windows EXE under [Download](#download) and on [GitHub Releases](https://github.com/heyalohaloha/kirin_hypha/releases) |
| macOS | macOS 12 or later, Universal (Apple Silicon and Intel): AU and VST3. Check the release notes for signed AAX Native availability. |
| Windows | Windows 10 or 11, x64: VST3. Check the release notes for signed AAX Native availability. |
| APP, SOUND, AUTO and SIGNAL | APP needs macOS 14.2+ or Windows 11 and a working local audio source. SOUND measures live playback. AUTO and SIGNAL measure with the DAW stopped, in the setups listed under [What each DAW can do](#daw-support). |
| DAWs | An available host for the installed format: VST3, Audio Unit on macOS, or Pro Tools for an explicitly listed AAX package. Format compatibility does not confirm that every feature works in every DAW. |
| Hosts with checked PRE/POST timing | Pro Tools (AAX), Logic Pro (AU), Studio One 6–7 / Studio Pro 8 (VST3), Cubase 16.0.5 on macOS (VST3) and REAPER (VST3); live comparison in Pro Tools uses 12.6 or later ([details](docs/manual/observation_domains.md#freq--where-the-chain-changed)) |
| Plug-in names | PRE Kirin Hypha and POST Kirin Hypha |
| Channels | Mono and stereo. SOUND requires stereo PRE and POST. 5.1-channel measurement is outside 1.1.60. |
| Pairs | Up to 12 PRE/POST pairs per project |
| Kirin OS | Not required for Watch or local comparison. Reference needs a Kirin OS license ([kirinmastering.com](https://kirinmastering.com)). |
| Built with | A Rust measurement core and a JUCE plug-in shell ([Building from source](#building-from-source)) |


<a id="daw-support"></a>
### What each DAW can do / DAWごとにできること

| DAW | OS, format / OS・形式 | Measurement and APP comparison, test build / 測定とアプリ比較（試験版） | Start AUTO or SIGNAL with the DAW stopped / 停止中のAUTO・SIGNALを始める |
| --- | --- | --- | --- |
| Logic Pro | Mac (macOS 14.2+), AU | Completed / 通した | Yes / 始められる |
| REAPER | Mac, VST3 | Completed / 通した | Yes / 始められる |
| REAPER | Windows, VST3 | Completed / 通した | Yes / 始められる |
| Cubase | Windows, VST3 | Completed / 通した | Yes / 始められる |
| Cakewalk Sonar | Windows, VST3 | Completed / 通した | Yes / 始められる |
| Studio Pro | Mac, AU | Not checked / 未確認 | Yes / 始められる |
| Studio Pro | Mac, VST3 | Not checked / 未確認 | Yes / 始められる |
| Studio Pro | Windows, VST3 | Completed / 通した | Yes / 始められる |
| Pro Tools | Mac (macOS 14.2+), AAX | Not checked / 未確認 | Yes / 始められる |
| Pro Tools | Windows, AAX | Completed / 通した | Yes / 始められる |
| Bitwig Studio | Mac, VST3 | Completed / 通した | Yes / 始められる |
| Ableton Live | Mac, VST3 | Completed / 通した | Yes / 始められる |

Status for 1.1.60: the third column records runs that included pre-release test builds. The fourth is where the release lets AUTO and SIGNAL start. / 1.1.60の状況：3列目の確認には、公開前の試験版を含みます。4列目は、公開の版でAUTO・SIGNALを開始できる組です。

Not checked on Mac: saving an Ableton Live set or a Bitwig Studio project with Hypha in it, then opening it again.

Macで確かめていない事：Hyphaを挿したAbleton LiveとBitwig Studioのプロジェクトを、保存して開き直す動作です。

For a new AUTO or SIGNAL run, stop the DAW and press Start when offered for the current route. In POST, open **MEASURE**, choose **AUTO** (QUICK: 34 items, about 7 minutes; FULL: 184 items, about 30) or **SIGNAL**, and press Start only when it is available for the current route. Use SOUND for live playback. A retained SIGNAL result can be viewed during playback; that does not start another measurement.

AUTO・SIGNALで新しく測るときは、DAWを停止し、現在の経路で開始が表示された場合に押します。POSTの **MEASURE** で **AUTO**（QUICKは34項目で約7分、FULLは184項目で約30分）か **SIGNAL** を選び、現在の経路で［開始］が有効な場合にだけ押します。再生中はSOUNDで測れます。再生中に保存済み・保持中のSIGNAL結果を見られても、新しい測定は始まりません。

Cubase on Mac, the REAPER AU build, and Live and Bitwig Studio on Windows cannot start a stopped measurement. Use SOUND while playing (REAPER can start it with VST3).

MacのCubase、REAPERのAU版、WindowsのLiveとBitwig Studioは、停止中の測定を開始できません。再生しながらSOUNDで測ります（REAPERはVST3版で開始できます）。

[Detailed records by DAW and feature / DAW・機能別の詳しい記録](docs/release/1.1.60-daw-feature-evidence.md)

[The first three minutes](docs/manual/first_three_minutes.md) · [初めての3分](docs/manual/first_three_minutes.ja.md)

### Where PRE and POST go

PRE and POST are separate plug-ins. Insert both on the same track or bus, around the processing
you want to measure:

```text
PRE Kirin Hypha  →  your processors  →  POST Kirin Hypha
```

POST works on its own and measures the audio at its position. With a PRE in the chain, opening
POST's window pairs POST with the PRE when exactly one PRE in the project has no POST; track
position and names are never used to guess a pair. Each chain can have its own pair. To compare
two processors on one track, place PRE1 → A → PRE2 → B → POST
([A/B comparison](docs/manual/ab_compare.md)).

<table>
<tr>
<td width="50%" valign="top"><b>Touches nothing</b><br>
Normal measurement passes the audio through unchanged, with zero added latency. 64-bit
floating-point audio keeps its full precision.</td>
<td width="50%" valign="top"><b>Before and after</b><br>
PRE before your chain, POST after it. Check the exact PRE connection before reading Δ.
If POST does not pair automatically, select the intended PRE (see [Pairing](docs/manual/pairing.md)).</td>
</tr>
<tr>
<td width="50%" valign="top"><b>A fair listen</b><br>
Switch PRE and POST at matched loudness while the DAW plays — or blind. Listening starts only
when you choose it.</td>
<td width="50%" valign="top"><b>Open to inspection</b><br>
GPLv3. See the known-signal tests and the coverage table below. A listed test is not a measurement result for your DAW.</td>
</tr>
</table>

**Measurement audit / 計測の検証範囲**

| Evidence / 根拠 | What was checked / 確認した範囲 |
| --- | --- |
| EBU v05 | In a test of a pre-release build, Hypha's measurement engine passed 68 mono/stereo files. Two surround files were measured with the reference library only. / この検証版のエンジンでモノ・ステレオ68本。残るサラウンド2本は参照ライブラリでのみ計測。 |
| FFmpeg 8.0.1 | Separate implementation checked the same 22 reported I/LRA/TP results on that audit. This does not cover maximum M/S, the plug-in screen, or all of EBU Mode. / 同監査で別実装22項目と照合。最大M/S、プラグイン画面、EBU Mode全体は対象外。 |
| Rust ebur128 / libebur128 | Related implementations used for a reference comparison, not independent certification. / 同系統の実装との比較であり、独立認証ではありません。 |
| ITU-R BS.2217-2 | On audit build `64745d0e`, file-based Integrated Loudness (I) on all 19 official mono and stereo files was within ±0.1 LKFS. / 検証版 `64745d0e` で、公式のモノ・ステレオ19本すべてのファイル積分ラウドネス（I）が許容差 ±0.1 LKFS に収まりました。 |
| Source tests / ソースの試験 | A test in the source is not a measured result in your DAW. / ソース内の試験の存在は、DAWでの測定結果ではありません。 |

[Audit and reproduction conditions](docs/hypha_bs1770_5_r128_v5_audit_20260831.en.md) · [日本語の監査記録](docs/hypha_bs1770_5_r128_v5_audit_20260831.md)

<details>
<summary>Contributor guides</summary>

[Build guide](docs/hypha_build_entry.md) · [Release qualification](docs/hypha_release_entry.md).
Commands and prerequisites are in [Building from source](#building-from-source).

</details>

## Start in under a minute

1. Insert **POST Kirin Hypha** on a bus or master.
2. Open **LEVEL** to read loudness, true peak and PSR. POST works on its own; Kirin OS is not
   required for real-time measurement.
3. To compare your processing, insert **PRE Kirin Hypha** before the processors and keep POST
   after them. With POST's window open, POST pairs with that PRE on its own and says **Paired with
   PRE**; **Unpair** is right there if you did not want it. When more than one PRE is free, click
   the badge at POST's top right, then choose that exact PRE under **PRE connection**. In REAPER, if
   POST identifies a PRE on another track, check the track and click the named badge once to pair.
   If it says only **+ PRE**, use the arrow beside it to open **PRE connection** and check
   the PRE before pairing.
4. Choose **POST** for the output's own readings or **Δ** for the difference from PRE. Explore
   **TIME**, **FREQ** and **SPACE** as you need them; **REF** compares references from Kirin OS.
5. To measure during playback, choose **POST → MEASURE → SOUND**. For a new stopped measurement,
   stop playback and recording, choose **AUTO** or **SIGNAL → PLAN**, and check that the master is silent.
   Press the displayed start confirmation only when available for your route; see the [stopped-measurement guide](docs/manual/measure_stopped.md).
   A PRE-only insert can show its own readings; for a comparison, add POST after processing.

Names are optional labels. PRE and POST do not need matching names, and track position is never used
to guess a pair. PRE captures the input state, while POST captures the output state and joins only
verified matching observations.

## What you can do

The screenshots in this section are from an earlier version; current screens differ in some details.

<table>
<tr>
<td width="50%" valign="top">
<img src="docs/media/readme/level.jpg" alt="LEVEL: momentary, short-term and integrated loudness, true peak, LRA, PLR and PSR above 60 seconds of history">
<br><b>Loudness now, and the last minute</b> · LEVEL<br>
Loudness (M / S / I), true peak, LRA, PLR and PSR above a minute of history.
Click a moment to hold it while measurement continues; step through every peak above −1 dBTP.
</td>
<td width="50%" valign="top">
<img src="docs/media/readme/freq.jpg" alt="FREQ: the cyan difference POST − PRE over the PRE and POST spectra">
<br><b>Which frequencies changed</b> · FREQ<br>
PRE, POST and their difference in LR, MID or SIDE, with a six-second field and a Focus Trail for
any frequency.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/media/readme/time.jpg" alt="TIME HISTORY: momentary and short-term loudness and true peak, with PSR below">
<br><b>What changed over time</b> · TIME / HISTORY<br>
Follow short-term and momentary loudness and true peak, with PSR in its own row below. (The
picture is from an earlier version and also shows PLR and CORR, which this view no longer shows.)
</td>
<td width="50%" valign="top">
<img src="docs/media/readme/space.jpg" alt="SPACE: stereo trace, L/R balance, correlation and the mono sum">
<br><b>What survives the mono sum</b> · SPACE<br>
A fine stereo trace, balance, correlation, and how much of each band survives the mono sum.
This SPACE example uses synthetic stereo samples rendered by the current editor.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/media/readme/listen.jpg" alt="Live PRE/POST compare: LEVEL Δ after MATCH, with PRE selected and END in the footer">
<br><b>Louder, or better?</b> · LISTEN<br>
Hear the signal before or after your processing at a matched level, without stopping playback.
Read the current alignment indication before comparing PRE with POST. If timing is not confirmed,
the displayed comparison does not establish a matching passage.
</td>
<td width="50%" valign="top">
<img src="docs/media/readme/blind.jpg" alt="PRE/POST Blind: two anonymous sources, SOURCE 1 and SOURCE 2, with REVEAL and END">
<br><b>Compare two numbered sources</b> · BLIND<br>
The source buttons show SOURCE 1 and SOURCE 2 at a fixed matched level. Hear both while the DAW plays, then use <b>REVEAL</b>
to see their assignments. Recovery guidance may name an endpoint; it is not a source assignment. In <b>ROUNDS</b> 5× or 10×, answer at least once and hear both
sources in the current round to reveal early. Sources are reshuffled between rounds;
<b>SAVE IMAGE</b> opens the result-image preview. With A/B, compare outboard gear and a plug-in on one track in the same way.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs/media/readme/ref_b.jpg" alt="Reference B: the last 10 seconds of your mix (A) beside a ranked set of four reference songs, with level match and spectral balance">
<br><b>Your mix beside your references</b> · Reference B (with Kirin OS)<br>
Rank your own reference songs against your mix (A) and hear each one at the same level, from its
chorus or your own cue, with the same spectrum definition.
</td>
<td width="50%" valign="top">
<img src="docs/media/readme/ref_c.jpg" alt="Reference C: the last 30 seconds of your mix and a 30-second reference cue on the same spectrum, with four-band differences and the cue timeline">
<br><b>A focused check on one cue</b> · Reference C<br>
Lay your mix over a chosen reference cue and read, band by band, where A has more or less. V
compares another version of the same song from the same place.
</td>
</tr>
</table>

<p align="center">
<img src="docs/media/readme/tour.gif" width="760" alt="An earlier Kirin Hypha tour">
<br><sub>Earlier walkthrough: Hybrid VU, LEVEL, TIME, FREQ, SPACE, LISTEN and PRE/POST Blind</sub>
</p>

In REF, drop an audio file on B to measure a target in the background, or use **MAKE TARGET** to save
the current A window (at least three seconds). Select a target on B to compare its spectrum and Balance.
These targets contain measurements only and cannot play audio. Up to 16 targets are kept in the
DAW project; audio and source paths are never saved. A Kirin OS license is required; registration and
measurement preparation in Kirin OS are unnecessary for these targets. File support uses JUCE's
basic formats: WAV, AIFF and FLAC; MP3 and M4A depend on the operating system.
Hypha 1.1.55 and 1.1.56 read only the first eight targets, and saving the project in those versions
keeps only those eight. See the [Reference manual](docs/manual/reference.md).

Also inside: the Hybrid VU with true-peak bars and clip lamps, the SHARP and LIVE timelines, the
time your chain takes between PRE and POST, and a screen in English or Japanese.

**Free, and more with Kirin OS.** Everything above except Reference works on its own, free — up to
12 PRE/POST pairs per project. With a Kirin OS license, Reference compares your mix with your own
library. DAW recording and live measurements are separate. See [Modes](#modes).

## Download

Download the latest public release from the website or the matching [GitHub Release](https://github.com/heyalohaloha/kirin_hypha/releases). Each listed installer includes PRE and POST.

| Platform | Installer | Plug-in formats |
|---|---|---|
| macOS 12+, Intel and Apple Silicon | [Download macOS Universal PKG](https://kirinmastering.com/downloads/kirin-hypha/macos?src=readme) | AU · VST3; AAX Native only if the listed installer includes it |
| Windows 10/11 x64 | [Download Windows x64 EXE](https://kirinmastering.com/downloads/kirin-hypha/windows?src=readme) | VST3; AAX Native only if the listed installer includes it |

Official macOS release packages and plug-ins are signed and notarized. Official Windows release
installers and plug-ins are Authenticode-signed. Close your DAW, run the installer, then reopen the DAW.
[Installation details](#installation) · [Release notes](https://github.com/heyalohaloha/kirin_hypha/releases/latest) · [All releases, with notes, checksums, source and recovery ZIP](https://github.com/heyalohaloha/kirin_hypha/releases).

<details>
<summary>Download verification and release provenance</summary>

Download the latest macOS or Windows release from the [Releases page](https://github.com/heyalohaloha/kirin_hypha/releases).

Use the signed, notarized package identified in the release notes. If macOS still reports a security problem, check the actual package signature and compare its SHA-256 with the official release. Download the exact package again if either differs, and do not install a package macOS still rejects.

```bash
# Inspect the installer signature
pkgutil --check-signature "Kirin-Hypha-<version>-macOS-Universal.pkg"

# Verify the download against the SHA-256 shown on the Releases page
shasum -a 256 "Kirin-Hypha-<version>-macOS-Universal.pkg"

```

The installer package has companion `.pkg.sha256` and artifact JSON assets on the Releases page.
Each release also includes a signed, notarized macOS Universal ZIP for manual recovery. Use the PKG
for normal installation. If you have a recovery ZIP, its included INSTALL.txt identifies its version. Use that matching
release and its companion manifest and checksums to verify the ZIP and source commit.

The Windows 10/11 x64 installer includes the PRE and POST VST3 plug-ins. If the release lists
an AAX Native variant, that installer also includes AAX PRE and POST and installs for all users. Only the VST3-only variant offers a current-user installation.
Release qualification checks the exact included plug-ins and installer for real DAW use, same-version repair,
upgrade from the preceding public release and isolated uninstall. This is not a result for an unsigned candidate.
[`docs/windows_external_validation.md`](docs/windows_external_validation.md) is the repeatable
real-machine regression checklist. Each release identifies its exact source commit and artifacts.

#### Release provenance

Published artifacts are immutable. If repository maintenance changes a public commit ID after a release, the commit recorded in that artifact remains its original build commit. [`docs/release_commit_map.json`](docs/release_commit_map.json) maps an affected artifact commit to the commit currently referenced by its release tag and records the verified source-equivalence scope.

Maintainers use the [public history identity contract](docs/public_history_identity.md): full commit
SHAs, SemVer tags, and PR numbers are authoritative; historical B numbers are supplemental labels.

</details>

<a id="optional-update-information"></a>
## Update information

The [latest public release](https://github.com/heyalohaloha/kirin_hypha/releases/latest) lists its changes
and installers. See also [What changes in 1.1.60](docs/release/1.1.60-whats-new-ten.md). To update, download the installer for your platform above, close your DAW, run
the installer and reopen the DAW.

**Automatic update checking is disabled: Hypha makes no update-check request.** Use the Information menu's English or
Japanese official download link to get a newer version. Hypha does not install updates automatically.

<details>
<summary>Update-check implementation for contributors</summary>

The source contains an optional checker and offline tests. No production verification key or
published update service is provisioned, so Hypha hides update status, automatic checking
and Check now, and makes no update-check HTTP request.

When a future release enables the service, checks use one fixed official manifest and a shared
24-hour limit including failures and cancellations. Update storage is separate from Kirin OS
identity, Reference and Record data. Network, verification and storage work runs outside audio
processing; no installation, license, Work or audio identifiers are sent. Invalid, expired or
unsigned information cannot announce a release. Normal use works offline.

See [update implementation and acceptance](docs/hypha_update_check_contract_20261005.md) for the
protocol, clock handling, storage failures and service qualification requirements.

</details>

## 更新情報

変更内容は[最新版のページ](https://github.com/heyalohaloha/kirin_hypha/releases/latest)に、インストーラーは上の [Download](#download) にあります。[1.1.60の新しい点](docs/release/1.1.60-whats-new-ten.md)もあります。DAW を閉じてインストーラーを実行し、終わったら DAW を開き直します。

## Modes

| Feature | Standalone | With Kirin OS |
|---|---|---|
| Watch mode | ✓ | ✓ |
| POST on-demand FREQ / SHARP / LIVE | ✓ | ✓ |
| Local PRE/POST Blind Compare | ✓ | ✓ |
| Live PRE/POST compare | ✓ | ✓ |
| [SOUND in POST](docs/manual/screen_and_keys.md#measure-in-post): live audio; stereo PRE/POST comparison when both cover the same 400 ms | ✓ | ✓ |
| [AUTO and SIGNAL in POST](docs/manual/screen_and_keys.md#auto-and-signal): test signals after verified stopped audio, route and device | Press Start when offered | Press Start when offered |
| [Compare your mix with another app](docs/manual/reference.md#compare-your-mix-with-another-app): APP | Requires live input; see setup | Requires live input; see setup |
| Reference A · B · C · V and VERSION BLIND | — | ✓ |

Kirin Hypha is free, and everything without Kirin OS above works as a standalone plug-in.
A supported OS does not prove that APP received local audio, compared it, and returned to DAW output on a particular DAW/build. 対応OSでも、当回のDAWでAPPの受音・比較・復帰を確認したとは限りません。

Reference libraries and Version Blind require a Kirin OS license. APP compares locally playing audio in POST on supported systems; the Reference-library license does not apply to it. Opening a saved MEASURE result in Kirin OS requires a compatible Kirin OS installation.

## Requirements

- macOS 12 or later (Apple Silicon and Intel)
- Windows 10 or 11, x64; Windows ARM64 builds and hosts are not verified.
- A VST3-compatible DAW, an Audio Unit-compatible DAW on macOS, or Pro Tools for AAX
- APP (comparing your mix with another app): macOS 14.2 or later, or Windows 11
- AUTO and SIGNAL: stop playback and recording; verify the current route and required quiet conditions. When the host and format are eligible and Start is offered, press it once. [What each DAW can do](#daw-support) lists where a stopped start is allowed.

The download listing identifies each installer's formats. macOS packages carry Universal PRE/POST
builds. The Windows installer carries x64 PRE/POST builds. AAX is Native, not AudioSuite, and is
included only where the download listing says so. Format availability and the feature-specific host
timing conditions in the [manual](#the-full-manual) are separate requirements.

**Not currently supported:** Linux · CLAP

## Design

Measured, not judged: Hypha reports what it captured. It sets no score, target or pass/fail of its own;
a target range on the Reference pages is the spread of the references you chose. During normal
measurement it does not generate, modify, attenuate, or delay audio. An explicit comparison audition
is a separate output-only path; it never rewrites the input, the captured PRE/POST measurements, or
Record data.

The known-signal tests document their expected values and measurement scope. They do not verify every display, host or release candidate. The
[BS.1770-5 / EBU R 128 v5 measurement audit](docs/hypha_bs1770_5_r128_v5_audit_20260831.md)
records the verified scope, including all 70 assets of the EBU Loudness Test Set v05.
Above 48 kHz, loudness is measured through the 24 kHz low-pass filter of ITU-R BS.1770-6.
[Design and channel scope](docs/manual/design.md) has the full contract.

## The full manual

Start with the [Hypha user guide / Hypha 利用ガイド](docs/manual/user_guide_index.md). It links to ordinary operation and troubleshooting in English and Japanese.

The manual is in [`docs/manual/`](docs/manual/). Each page starts with a short summary.

- <a id="channel-scope"></a>[Design and channel scope](docs/manual/design.md): what Hypha never
  does to the audio, display smoothing, the measurement audit, and mono / stereo scope.
- <a id="screen-language"></a><a id="keys"></a>[Screen language and keys](docs/manual/screen_and_keys.md):
  the English or Japanese screen and the keyboard shortcuts.
- [MEASURE in POST](docs/manual/screen_and_keys.md#measure-in-post):
  AUTO and SIGNAL measurements, SOUND, saving results and opening saved files in Kirin OS.
- [Start AUTO or SIGNAL with the DAW stopped](docs/manual/measure_stopped.md) ·
  [DAWを停止したままAUTO・SIGNALを始める](docs/manual/measure_stopped.ja.md) ·
  Ableton Live: [English](docs/manual/ableton_measurement_status.md) / [日本語](docs/manual/ableton_measurement_status.ja.md) ·
  Bitwig Studio: [English](docs/manual/bitwig_measurement_status.md) / [日本語](docs/manual/bitwig_measurement_status.ja.md) ·
  [What each DAW can do](docs/manual/host_feature_index.md)
- [ほかのアプリの音と比べる（日本語）](docs/manual/reference.ja.md)
- <a id="observation-domains"></a>[Observation domains](docs/manual/observation_domains.md): LEVEL,
  TIME (HISTORY, RUN, SHARP, LIVE), FREQ, SPACE and chain time, with the host clock rules for
  PRE/POST differences.
- [Troubleshooting / 困ったとき](docs/manual/troubleshooting.md): symptoms, screen messages and no sound
  ([first-time stumbles](docs/manual/trouble.md)).
- [Reading measurement labels / 測定表示の用語](docs/manual/measurement_label_glossary.md)
- [Check the numbers with sound](docs/manual/check_the_numbers.md) · [音で数字を確かめる](docs/manual/check_the_numbers.ja.md)
- <a id="what-it-measures"></a>[What it measures](docs/manual/what_it_measures.md): every metric
  with its window, unit and standard.
- <a id="installation"></a><a id="sandbox--privacy-audio-unit"></a>[Installation and Audio Unit sandbox](docs/manual/installation.md):
  install folders on macOS and Windows, what the installers remove first, and the AU file access.
- <a id="pairing-pre-and-post"></a>[Pairing PRE and POST](docs/manual/pairing.md): automatic pairing,
  choosing a PRE, names and duplicated instances.
- <a id="watch-mode"></a>[Watch mode](docs/manual/watch.md): the real-time display, the header
  buttons, small sizes and the Hybrid VU.
- <a id="live-prepost-compare"></a><a id="reaper-listen-timing"></a>[Live PRE/POST compare](docs/manual/live_compare.md):
  LISTEN, MATCH and AUTO, and the timing conditions in each host.
- <a id="local-prepost-blind-compare"></a>[Local PRE/POST Blind Compare](docs/manual/blind.md):
  BLIND with numbered source buttons and assignments shown on REVEAL.
- <a id="ab-hardware-and-plug-in-comparison"></a>[A/B: hardware and plug-in comparison](docs/manual/ab_compare.md):
  two processors compared with PRE1 → A → PRE2 → B → POST.
- <a id="reference-from-kirin-os"></a>[Reference from Kirin OS](docs/manual/reference.md): A, B, C
  and V, measured targets and Version Blind (Kirin OS license).
- [Compare your mix with another app](docs/manual/reference.md#compare-your-mix-with-another-app):
  select an app in POST, match its level and switch between it and your DAW.
- <a id="record-mode-kirin-os-required"></a><a id="kirin-os-ecosystem"></a>[Existing Record files and Kirin OS](docs/manual/record.md):
  where to find saved `.kirin` records and what they do not reopen.
- [Building from source](docs/manual/building_from_source.md): prerequisites, full-format builds and
  pluginval.
- <a id="maintainer-release-packaging"></a>[Maintainer release packaging](docs/manual/release_packaging.md):
  the signed PKG, the recovery ZIP, the Windows installer and the release gates.

- [Installing on a Mac](docs/manual/installation-mac.md) / [Mac への導入](docs/manual/installation-mac.ja.md) ·
  [Installing on Windows](docs/manual/installation-windows.md) / [Windows への導入](docs/manual/installation-windows.ja.md) ·
  [導入と更新](docs/manual/installation.ja.md): first installation, updating from 1.1.59 and removal.
- [When you hear nothing / 音が出ないとき](docs/manual/no_sound.md)
- [AUTO progress and saved history / AUTOの進み方と保存済みの履歴](docs/manual/auto_progress.md) ·
  [Where to find the device buffer / 装置バッファの確認先](docs/manual/device_buffer_guide.md)
- 日本語の頁: [画面・言語・キー](docs/manual/screen_and_keys.ja.md) · [PREとPOSTの接続](docs/manual/pairing.ja.md) ·
  [Watch](docs/manual/watch.ja.md) · [各画面で読める値](docs/manual/observation_domains.ja.md) ·
  [測定値と単位](docs/manual/what_it_measures.ja.md) · [再生中の聴き比べ](docs/manual/live_compare.ja.md) ·
  [BLIND](docs/manual/blind.ja.md) · [A/B](docs/manual/ab_compare.ja.md) · [保存したRecordファイル](docs/manual/record.ja.md) ·
  [困ったとき](docs/manual/troubleshooting.ja.md) · [初めての人がつまずく 10 個](docs/manual/trouble.ja.md) · [音が出ないとき](docs/manual/no_sound.ja.md)

Technical references do not certify a host or installer: [what VU and LEVEL show after stop (Japanese)](docs/manual/watched_level_after_stop.ja.md), and
[Windows device verification procedure (Japanese)](docs/manual/windows_u07_host_verification.ja.md).

## Building from source

```bash
git clone --recurse-submodules https://github.com/heyalohaloha/kirin_hypha.git
cd kirin_hypha
node scripts/build_hypha.mjs --without-aax
```

This quick build makes unsigned PRE/POST AU + VST3 Universal on macOS and VST3 x64 on Windows,
without the AAX SDK or iLok. It does not replace the full-format release gates.
[Building from source](docs/manual/building_from_source.md) covers the prerequisites, the
full-format build and pluginval. Contributors: read [CONTRIBUTING.md](CONTRIBUTING.md), the
[build guide](docs/hypha_build_entry.md) and [release qualification](docs/hypha_release_entry.md).

## License

[GNU General Public License v3.0](LICENSE)

Kirin Hypha is released under GPLv3 to keep the measurement layer auditable. The numbers a tool produces should be inspectable — any user, researcher, or engineer can read the code that generated them. Derivative works inherit the same openness.

Release downloads include the Corresponding Source archive and third-party license notices.
The archive retains the GPL-covered AAX SDK source used by the build. The PACE signature
verification component included with AAX is covered by its separate PACE terms; see the Legal
notices delivered with the installer and recovery ZIP.

## Acknowledgements

Built on [JUCE](https://juce.com). The legacy VST3 identity and state compatibility path uses
[nih-plug](https://github.com/robbert-vdh/nih-plug) by Robbert van der Helm.

*Kirin Hypha — observation, kept simple.*
