#pragma once
#include "../HyphaCheckingMark.h"
#include "AutoBodyReturnPresentation.h"
#include "AutoCurrentItemViewPoll.h"
#include "AutoCurrentAndHistoricalView.h"
#include "MeasureUnsupportedCopy.h"
#include "AutoMeasuredEta.h"
#include "../HyphaLanguage.h"
#include "MeasureCompactInventory.h"
#include "SignalFamilies.h"
#include "../HyphaPresentationContext.h"
#include <juce_gui_basics/juce_gui_basics.h>
namespace hypha::measure_face
{
using Box = juce::Rectangle<int>;
using Dot = juce::Point<float>;
#if JUCE_WINDOWS
inline constexpr bool onWindowsBuild = true; // 案内の文は、その OS の分だけを出す
#else
inline constexpr bool onWindowsBuild = false;
#endif
struct MeasureLayout
{
    Box header, main, rail, controls, chart;
    explicit MeasureLayout (Box panel)
    {
        auto inside = panel.reduced (6);
        header = inside.removeFromTop (24);
        controls = inside.removeFromBottom (30);
        rail = inside.removeFromRight (juce::jlimit (112, 162, inside.getWidth() * 17 / 100));
        main = inside.withTrimmedRight (6);
        chart = main.reduced (42, 23);
    }
    // SIGNAL only: share this geometry between rendering and button hit tests.
    // AUTO and RESULT keep the full inventory rail.
    bool showsFamilyStrip() const noexcept { return main.getWidth() >= 250 && main.getHeight() >= 8 * 18; }
    // Only the shortest selected SIGNAL plan uses the compact rails.
    // This geometry is also used by the real PLAN/LOCK/REMEASURE controls.
    MeasureLayout compactSelectedSignalPlan() const
    {
        if (showsFamilyStrip() || main.getHeight() >= 46) return *this;
        auto out = *this;
        out.header.setHeight (18);
        out.controls = controls.withTop (controls.getBottom() - 22);
        out.main = main.withTop (out.header.getBottom()).withBottom (out.controls.getY());
        out.rail = rail.withTop (out.header.getBottom()).withBottom (out.controls.getY());
        out.chart = out.main.reduced (42, 23);
        return out;
    }
    Box familyStrip() const
    { return showsFamilyStrip() ? main.withWidth (juce::jmin (124, main.getWidth() / 2)) : Box {}; }
    int planInset() const { return juce::jmax (0, rail.getWidth() - 116); }
    Box planPlot() const
    {
        return showsFamilyStrip() ? main.withRight (main.getRight() + planInset()).withTrimmedLeft (familyStrip().getWidth())
                                  : main.withRight (rail.getRight());
    }
    Box familyRow (int i) const
    {
        const auto strip = familyStrip();
        const int first = strip.getHeight() * i / 8;
        return strip.withY (strip.getY() + first).withHeight (strip.getHeight() * (i + 1) / 8 - first);
    }
    static constexpr const char* stopCodeForPair (bool currentPairUnverified) noexcept
    {
        return currentPairUnverified ? "BLOCKED STOPPED PAIR" : "STOP";
    }
    static constexpr const char* dawProcessingStopped = "BLOCKED DAW PROCESSING STOPPED";
    static constexpr const char* rejectedRequest (bool automatic) noexcept
    {
        return automatic ? "AUTO state changed. Wait for Start and try again." : "SIGNAL request not accepted. Wait until Start is available, then press it once.";
    }
    static constexpr const char* autoBodyIncomplete() noexcept
    { return "Measurement did not complete."; }
    static constexpr const char* autoBodyNoSavedResult() noexcept
    { return "No results were saved for this attempt."; }
    static constexpr const char* acceptedRequest() noexcept
    { return "Request accepted. Waiting for PRE and POST to confirm the current signal."; }
    // ready = false says only that Hypha is still checking; the button keeps its own reason.
    static juce::String confirmationHelp (bool ready, bool japanese, bool asking = false)
    {
        if (! ready)
            return japanese ? juce::String::fromUTF8 (u8"PRE と DAW を確認しています。")
                            : juce::String ("Wait while Hypha checks PRE and DAW.");
        const auto say = [japanese] (const char* en, const char* ja)
        { return juce::String::fromUTF8 (japanese ? ja : en); };
        if (asking)
            return say ("Did the master meter stay still? If it moved or you heard a sound, press Stop, then check sends and monitoring.",
                        u8"マスターのメーターは動きませんでしたか？動くか聞こえたら「停止」を押します。センドやモニターを見直します。");
        // How many presses follow is the engine's to decide: never promise a count here.
        return say (u8"Keep the DAW stopped and watch the master meter. It checks −60, then −40 dBFS.",
                    u8"DAWを停止したまま、マスターのメーターを見ながら押します。−60、−40 dBFSの順に確認します。");
    }
    // Presentation only: keep the existing cause. An unavailable control
    // does not establish stopped processing, recovery, or a fresh trial.
    static bool ordinaryRemeasurePendingCopy (const juce::String& code, bool visibleRemeasure,
                                              bool ready, bool busy)
    {
        return visibleRemeasure && ! ready && ! busy && (code == "BLOCKED CUBASE NO RECENT PROCESSING"
            || code == "BLOCKED CUBASE GEOMETRY ONLY" || code == "BLOCKED CUBASE NATIVE CLOCK UNVERIFIED");
    }
    // Keep the last actual result separate from a rejection of the next run.
    static juce::String nextRequestStatus (const juce::String& history,
                                           bool tail, bool hostValid, const char* nextReason)
    {
        if (tail) return "TAIL ACTIVE";
        return !hostValid && nextReason ? juce::String (nextReason) : history;
    }
    static bool preferObservedAaxBlock (const juce::String& code)
    {
        return code == "BLOCKED AAX TRANSPORT UNCONFIRMED"
            || code == "BLOCKED AAX NO RECENT PROCESSING"
            || code == "BLOCKED AAX RECORDING OR BYPASS"
            || code == "BLOCKED AAX PLAYBACK ENGINE"
            || code == "BLOCKED AAX MAC OUTPUT BUFFER";
    }
    // SIGNAL can draw only two lines; AUTO has a single short status strip.
    static juce::String compactBlockText (const juce::String& code)
    {
        if (code == unverifiedStoppedCopy) return "No stopped test for this DAW/format.\nPlay for SOUND. For apps, try APP.";
        if (code == "BLOCKED PRE POST BUILD MISMATCH") return "Different PRE and POST versions.\nQuit and reopen the DAW.";
        if (code == "BLOCKED WIN SIGNAL FAMILY") return "Stopped SIGNAL unverified.\nPlayback: measure in SOUND.";
        if (code == "BLOCKED WIN SIGNAL CLOCK") return "Stopped timing unverified.\nPlayback: measure in SOUND.";
        if (code == "BLOCKED WIN SIGNAL BUFFER") return "Device buffer unverified.\nPlayback: measure in SOUND.";
        if (code == "BLOCKED PLAYING") return "Playback is running.\nStop playback; wait for Start.";
        if (code == "BLOCKED AU LOGIC PLAYING") return "Logic is playing.\nStop playback; use the empty track.";
        if (code == "BLOCKED LOGIC ROUTE") return "Logic route unconfirmed.\nEmpty instrument track, not Stereo Out.";
        if (code == "BLOCKED LOGIC PRE CHECK NOT QUIET") return "Sound during silence check.\nStop the measurement track input.";
        if (code == dawProcessingStopped) return "DAW processing has stopped.\nBring the DAW window to the front.";
        if (code == "BLOCKED CUBASE READING PAIR") return "Checking PRE and POST.\nKeep playback stopped.";
        if (code == "BLOCKED STUDIO NO RECENT PROCESSING") return "No stopped processing.\nCheck that PRE and POST are enabled.";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY") return "Stopped size unconfirmed.\nFor playback, use SOUND.";
        if (code == "BLOCKED AAX TRANSPORT UNCONFIRMED") return "Playback state unconfirmed.\nPlay, then stop once.";
        if (code == "BLOCKED VST CALLBACK SIZE CHANGING") return "Processing size is changing.\nKeep the settings and wait.";
        if (code == "BLOCKED AU LOGIC STOPPED CALLBACK")
            return "No stopped audio from Logic.\nEmpty instrument track, not Stereo Out.";
        if (code == "BLOCKED AU HOST IDENTITY")
            return "DAW identity unconfirmed.\nCheck the AU plug-in.";
        if (code == "BLOCKED REAPER FAMILY") return "REAPER format not confirmed.\nCheck PRE and POST formats.";
        if (code == "BLOCKED REAPER DEVICE BUFFER") return "Device buffer unconfirmed.\nCheck Audio > Device.";
        if (code == "BLOCKED REAPER NO RECENT PROCESSING")
            return "Keep REAPER in front.\nCheck Run FX when stopped.";
        if (code == "BLOCKED CUBASE NO RECENT PROCESSING")
            return "No stopped processing.\nTurn on track Monitor.";
        if (code == "BLOCKED SONAR DEVICE BUFFER")
            return "I/O buffer unverified.\nOpen Driver Settings.";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER")
            return "Device buffer unverified.\nCheck Audio Setup > Audio Device.";
        if (code == "BLOCKED CUBASE STOPPED TIMING")
            return "Cubase timing unverified.\nKeep stopped; check PRE and POST.";
        if (code == "BLOCKED CUBASE NATIVE CLOCK UNVERIFIED")
            return "Shared timing unverified.\nCheck PRE and POST.";
        if (code == "BLOCKED CUBASE DEVICE BUFFER")
            return "Cubase buffer unverified.\nCheck Studio Setup.";
        if (code == "BLOCKED PLAN LISTEN ONLY") return "Saved result only.\nChoose a measurement plan.";
        if (code == "BLOCKED PLAN FORMAT CHANGED") return "Audio setup changed.\nChoose a new plan.";
        if (code == "BLOCKED PLAN INCOMPLETE SINE CYCLE") return "Partial sine cycle.\nTry 1000 Hz for 1 second.";
        if (code == "BLOCKED PLAN LEVEL DURATION GRID") return "Duration off the 0.1 s grid.\nStart with 0.4 seconds.";
        if (code == "BLOCKED HOST") return "Stopped route unconfirmed.\nCheck the PRE/POST pair.";
        if (code == "BLOCKED REAPER AU DEVICE SOURCE") return "REAPER AU buffer unconfirmed.\nCheck Audio > Device.";
        if (code == "BLOCKED BUFFER") return "I/O buffer unconfirmed.\nCheck DAW audio settings.";
        if (code == "BLOCKED BUFFER SOURCE") return "Buffer unconfirmed.\nCheck the device buffer.";
        if (code == "BLOCKED CUBASE GEOMETRY ONLY") return "Stopped audio received.\nCheck Studio Setup.";
        if (code == "BLOCKED AAX RECORDING OR BYPASS")
            return "Recording or bypass active.\nStop recording; check bypass.";
        if (code == "BLOCKED AAX PLAYBACK ENGINE") return "Buffer unconfirmed.\nOpen Playback Engine.";
        if (code == "BLOCKED AAX MAC OUTPUT BUFFER") return "Output device unconfirmed.\nOpen Playback Engine.";
        if (code == "BLOCKED AAX NO RECENT PROCESSING") return "No stopped processing.\nTurn off Dynamic Plugin Processing.";
        if (code == "BLOCKED OS") return "Needs macOS 14.2 or later.\nCheck About This Mac.";
        if (code == "BLOCKED AU SEPARATE PROCESS") return "PRE and POST run apart.\nCheck PRE and POST.";
        if (code == "BLOCKED ADMISSION") return "Preparing to measure.\nKeep playback stopped.";
        if (code == "BLOCKED NO PRE CHOSEN") return "Press the box at the top right.\nPick the Hypha before your plug-in.";
        if (code == "BLOCKED NO PRE FOUND") return "No PRE yet.\nAdd PRE before the plug-in.";
        if (code == "BLOCKED SONAR NO RECENT PROCESSING") return "No stopped processing.\nCheck Audio Engine and FX.";
        if (code == "BLOCKED POST") return "Measure from POST.\nOpen POST > MEASURE.";
        if (code == "BLOCKED MODE") return "Select the mode first.\nChoose AUTO or SIGNAL.";
        if (code == "BLOCKED CONTROL") return "Not ready to measure yet.\nKeep playback stopped."; // the catch-all: never a PRE problem
        return blockText (code);
    }
    // Start controls use the reason plus one next step, never an action label.
    // Keep the detailed body guidance separate (including its safety conditions).
    static juce::String startBlockText (const juce::String& code)
    {
        if (code == "BLOCKED NO PRE CHOSEN" || code == "BLOCKED NO PRE FOUND") return blockText (code);
        if (code == "BLOCKED AMBIGUOUS PAIR") return "Multiple measurement pairs.\nKeep only the test pair.";
        if (code == "BLOCKED AU CLOCK PENDING") return "Timing is being checked.\nKeep playback stopped.";
        if (code == "BLOCKED AU FORMAT") return "Plug-in format mismatch.\nCheck rate and channels.";
        if (code == "BLOCKED AU INITIALISING") return "AU measurement preparing.\nWait with playback stopped.";
        if (code == "BLOCKED AU LOGIC BUFFER") return "Logic buffer unverified.\nCheck Logic audio output.";
        if (code == "BLOCKED AU NO CALLBACK") return "No stopped audio processing.\nSelect the empty measurement track.";
        if (code == "BLOCKED AU POSITION") return "Stopped position unverified.\nReselect the measurement track.";
        if (code == "BLOCKED AU RECORDING OR BYPASS") return "Recording, render or bypass active.\nCheck recording and bypass.";
        if (code == "BLOCKED AU RENDER CLOCK") return "DAW timing unavailable.\nReselect the measurement track.";
        if (code == "BLOCKED AU TRANSPORT") return "Stopped state unverified.\nSelect the measurement track.";
        if (code == "BLOCKED CLOCK") return "DAW timing unverified.\nCheck the stopped measurement track.";
        if (code == "BLOCKED CUBASE MAC OUTPUT ONLY") return "Cubase processing unverified.\nCheck the PRE/POST signal path.";
        if (code == "BLOCKED CUBASE OBSERVATION CHANGED") return "Cubase stopped timing changed.\nCheck the current PRE/POST pair.";
        if (code == "BLOCKED IDENTITY") return "PRE/POST pair unverified.\nCheck their versions.";
        if (code == "BLOCKED LOGIC DUPLICATE POST") return "Duplicate POST identity.\nUse a new POST instance.";
        if (code == "BLOCKED LOGIC DUPLICATE PRE") return "Duplicate PRE identity.\nUse a new PRE instance.";
        if (code == "BLOCKED LOGIC PRE") return "PRE is not ready.\nEnd any other measurement.";
        if (code == "BLOCKED NATIVE FORMAT CHANGED") return "Audio format changed.\nWait with playback stopped.";
        if (code == "BLOCKED OFFLINE RENDER") return "Rendering in progress.\nWait for the render to end.";
        if (code == "BLOCKED OTHER MEASUREMENT") return "Another measurement is active.\nWait for it to finish.";
        if (code == "BLOCKED OUTPUT") return "Audio output in use.\nWait for audio to end.";
        if (code == "BLOCKED PAIR") return "PRE and POST not paired.\nSelect PRE in POST.";
        if (code == "BLOCKED PENDING") return "Measurement status unverified.\nWait with playback stopped.";
        if (code == "BLOCKED PLAN") return "SIGNAL plan unverified.\nChoose the measurement plan again.";
        if (code == "BLOCKED PLUGIN INITIALISING") return "Measurement preparing.\nWait with playback stopped.";
        if (code == "BLOCKED PRE UNAVAILABLE") return "Selected PRE unavailable.\nCheck the PRE/POST pair.";
        if (code == "BLOCKED PRE NOT RUNNING") return "PRE is not running (bypassed or stopped).\nTurn PRE's bypass off.";
        if (code == "BLOCKED PREPARATION LONG") return "Preparation is taking longer.\nCheck the selected PRE.";
        if (code == "BLOCKED SIGNAL OUTPUT") return "Test signal still mutes POST.\nAfter Stop: Release SIGNAL output now.";
        if (code == "BLOCKED MUTES LEFT") return "Earlier tests still mute output.\nAdd one POST; restore output.";
        if (code == "BLOCKED STOPPED PAIR") return "PRE stop unverified.\nConfirm normal output.";
        if (code == "BLOCKED PLAYING") return "Playback is running.\nStop playback.";
        if (code == "BLOCKED AU LOGIC PLAYING") return "Logic is playing.\nStop playback.";
        if (code == "BLOCKED CUBASE STOPPED TIMING") return "Cubase timing unverified.\nCheck PRE and POST.";
        if (code == "BLOCKED PLAN LEVEL DURATION GRID") return "Duration off the 0.1 s grid.\nUse 0.4 seconds.";
        if (code == "BLOCKED AAX RECORDING OR BYPASS") return "Recording, render or bypass active.\nCheck recording and bypass.";
        if (code == "BLOCKED REAPER AU DEVICE SOURCE") return "REAPER AU buffer unverified.\nCheck Audio > Device.";
        if (code == "BLOCKED LOGIC ROUTE") return "Logic route unconfirmed.\nEmpty instrument; not Stereo Out.";
        if (code == "BLOCKED AU LOGIC STOPPED CALLBACK") return "No stopped audio from Logic.\nEmpty instrument; not Stereo Out.";
        return compactBlockText (code);
    }
#include "MeasureLayoutAutoInventoryTextPart.h"
    static juce::String blockText (const juce::String& code)
    {
        if (code == unverifiedStoppedCopy) return compactBlockText (code);
        if (code == "BLOCKED PRE POST BUILD MISMATCH") return "PRE and POST are different versions. Quit and reopen the DAW. If it stays, install Hypha again.";
        if (code == "BLOCKED PREPARATION LONG") return "Still preparing. Check selected PRE and DAW audio settings. Keep playback stopped.";
        if (code == "BLOCKED WIN SIGNAL FAMILY" || code == "BLOCKED WIN SIGNAL CLOCK"
            || code == "BLOCKED WIN SIGNAL BUFFER") return compactBlockText (code);
        if (code == dawProcessingStopped) return "Audio processing from the DAW has stopped. Bring the DAW window to the front. If it stays stopped, play once and stop.";
        if (code == "BLOCKED REAPER FAMILY")
            return "This REAPER format is not confirmed for stopped AUTO or SIGNAL. Check that PRE and POST use the same plug-in format in this project. Pause playback and recording; wait for Start.";
        if (code == "BLOCKED HOST") return "Stopped audio is unconfirmed.\nChoose the measurement track,\nthen its PRE in POST.";
        if (code == "BLOCKED BUFFER") return "I/O buffer unconfirmed. Check the selected output and its buffer in the DAW audio settings. Leave playback stopped. The setting alone does not confirm stopped processing.";
        if (code == "BLOCKED REAPER DEVICE BUFFER")
            return "REAPER device buffer unverified. Check Audio > Device; close Preferences if open. Keep playback stopped; a render block size is not the device buffer.";
        if (code == "BLOCKED REAPER AU DEVICE SOURCE")
            return "REAPER AU: device buffer not confirmed. Check Audio > Device, then close Preferences. Leave playback stopped.";
        if (code == "BLOCKED SONAR DEVICE BUFFER")
            return "Sonar/Cakewalk I/O buffer is unverified.\nCheck the device buffer in Preferences > Audio > Driver Settings.\nIf Hypha shows Device buffer for AUTO and SIGNAL, confirm that value there. Keep playback stopped.";
        if (code == "BLOCKED BUFFER SOURCE") return "Device buffer not confirmed. Open the DAW audio settings and check the device and buffer size. Do not start playback.";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER")
            return "Device buffer unverified. In Audio Setup > Audio Device, check Device Buffer Size (Studio One: Device Block Size), not Dropout Protection. Choose the same device buffer in Hypha if offered. Keep playback stopped. The setting alone does not verify shared PRE/POST timing. To measure playback instead, choose SOUND.";
        if (code == "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY") return "Mac output buffer verified. Studio Pro processing size while stopped is unverified.\nAudio Setup: check Device Buffer Size, not Dropout Protection. That setting alone does not confirm the processing size.\nTo measure playback instead, choose SOUND.";
        if (code == "BLOCKED CUBASE READING PAIR") return "Cubase measurement is reading the current pair. Leave playback stopped; no re-pairing is needed for this wait.";
        if (code == "BLOCKED CUBASE OBSERVATION CHANGED") return "Cubase stopped timing no longer matches this PRE or POST instance. Keep playback stopped and check the current pair.";
        if (code == "BLOCKED CUBASE NATIVE CLOCK UNVERIFIED")
            return "Cubase sends stopped audio. Shared PRE/POST timing is unverified. Check PRE and POST on the same measurement track; leave playback stopped.";
        if (code == "BLOCKED CUBASE STOPPED TIMING")
            return "Cubase stopped timing is not confirmed. If Audio Mixdown is open, close it. Keep playback stopped and check the current PRE and POST.";
        if (code == "BLOCKED CUBASE MAC OUTPUT ONLY")
            return "Mac output buffer observed. Cubase processing size and the PRE/POST pair are unverified. Check the same signal path, then retry.";
        if (code == "BLOCKED CUBASE DEVICE BUFFER")
            return "Open Studio Setup and check the audio driver buffer. Leave playback stopped.";
        if (code == "BLOCKED CUBASE GEOMETRY ONLY") return "Stopped blocks received.\nCheck Studio Setup driver buffer.\nBlock size is not the device buffer.";
        if (code == "BLOCKED AAX PLAYBACK ENGINE") return "In Pro Tools, open Playback Engine and check H/W Buffer Size. Close the window and leave playback stopped.";
        if (code == "BLOCKED AAX MAC OUTPUT BUFFER")
            return "In Pro Tools, open Playback Engine and check the output device and H/W Buffer Size. Leave playback stopped.";
        if (code == "BLOCKED REAPER NO RECENT PROCESSING")
            return "REAPER is not sending audio while stopped. Keep REAPER in front: it can close its audio device while another app is in front. Then check Preferences > Audio > Playback > Run FX when stopped.";
        if (code == "BLOCKED CUBASE NO RECENT PROCESSING")
            return "No stopped audio from Cubase. Turn on Monitor on this track. If it stays, open Settings > Plug-ins > Advanced and turn off \"Suspend VST 3 Plug-in Processing When no Audio Signals are Received\" if enabled.";
        if (code == "BLOCKED STUDIO NO RECENT PROCESSING" && onWindowsBuild) return "No stopped audio from Studio Pro or Studio One. Check that PRE and POST are enabled in the standard monitoring path. Keep Studio Pro in front.";
        if (code == "BLOCKED STUDIO NO RECENT PROCESSING") return "No stopped audio from Studio Pro or Studio One. Check that PRE and POST are enabled in the standard monitoring path.";
        if (code == "BLOCKED SONAR NO RECENT PROCESSING")
            return "No stopped audio from Sonar/Cakewalk.\nCheck Audio Engine and enable Always Stream Audio Through FX in Preferences > Audio > Playback and Recording. Keep playback stopped.";
        if (code == "BLOCKED AAX TRANSPORT UNCONFIRMED") return "Pro Tools has not confirmed it is stopped and not recording. Play and stop once, then select the empty measurement track.";
        if (code == "BLOCKED AAX NO RECENT PROCESSING") return juce::String::fromUTF8 ("Pro Tools is not sending stopped audio.\nTurn off Dynamic Plugin Processing in Setup → Playback Engine.");
        if (code == "BLOCKED OS") return "Needs macOS 14.2 or later.\nCheck About This Mac before Start.";
        if (code == "BLOCKED IDENTITY") return "PRE/POST pair unverified. Check that both use the same version.";
        if (code == "BLOCKED PAIR") return "PRE and POST not paired. In POST, select the PRE just before it on the same track; wait for Start.";
        if (code == "BLOCKED STOPPED PAIR")
            return "PRE unverified. Confirm normal output, then select PRE again before a new run.";
        if (code == "BLOCKED PLAN LISTEN ONLY") return "This SIGNAL plan only reads a saved result. Choose a measurement plan to start.";
        if (code == "BLOCKED PLAN FORMAT CHANGED") return "The SIGNAL plan is for another DAW format or buffer. Choose a plan for the current setup.";
        if (code == "BLOCKED PLAN INCOMPLETE SINE CYCLE") return "LEVEL x FREQ needs whole sine cycles. Adjust the frequency or duration, for example 1000 Hz for 1 second.";
        if (code == "BLOCKED PLAN LEVEL DURATION GRID") return "LEVEL needs at least 0.4 seconds in 0.1-second steps. Try 0.4 or 0.5 seconds.";
        if (code == "BLOCKED PLAN") return "SIGNAL plan unverified. Choose it again; wait for Start.";
        if (code == "BLOCKED OFFLINE RENDER") return "Render in progress. When it ends, stop playback; press Start when available.";
        if (code == "BLOCKED OUTPUT") return "Audio output in use. Wait for audition, recording or render to end; then wait for Start.";
        if (code == "BLOCKED SIGNAL OUTPUT")
            return "Hypha's test signal is still muting POST. If it stays after the measurement stops, choose Release SIGNAL output now in MENU.";
        if (code == "BLOCKED MUTES LEFT") return "Earlier measurements still mute the output. Add one new POST. Lower the monitor level, then choose Release SIGNAL output now in MENU. Wait for Start.";
        if (code == "BLOCKED OTHER MEASUREMENT") return "Wait for the other measurement to finish";
        if (code == "BLOCKED PRE UNAVAILABLE") return "Selected PRE unavailable. Leave playback stopped and check the pair and active comparisons.";
        if (code == "BLOCKED PRE NOT RUNNING") return "PRE is not running (bypassed or stopped). Turn PRE's bypass off.";
        if (code == "BLOCKED AMBIGUOUS PAIR") return "Multiple PRE or POST choices are active. Keep only the test pair for this measurement.";
        if (code == "BLOCKED ADMISSION") return "Preparing stopped measurement. Keep playback stopped and wait for Start to become available.";
        if (code == "BLOCKED NO PRE CHOSEN") return "Press the box at the top right\nto pick the Hypha before your plug-in.";
        if (code == "BLOCKED NO PRE FOUND") return "Insert Hypha PRE\nbefore the plug-in you want to measure.";
        if (code == "BLOCKED POST") return "Open POST, then choose MEASURE.";
        if (code == "BLOCKED MODE") return "In MEASURE, choose AUTO or SIGNAL. In SIGNAL, choose a measurement plan.";
        if (code == "BLOCKED CLOCK") return "DAW audio timing unverified. Stop playback, select the measurement track and wait for Start.";
        if (code == "BLOCKED AU LOGIC STOPPED CALLBACK")
            return "No stopped audio from Logic. Select the empty software instrument track (not Stereo Out), with PRE then POST enabled. Leave playback stopped; wait for Start.";
        if (code == "BLOCKED LOGIC PRE CHECK NOT QUIET")
            return "Sound present during the silence check. On the isolated instrument track, stop MIDI or other input; wait for Start.";
        if (code == "BLOCKED AU NO CALLBACK") return "No stopped audio processing. Select the empty measurement audio track; keep the DAW stopped.";
        if (code == "BLOCKED AU LOGIC BUFFER") return "Logic output buffer unverified. Check the project's audio output.";
        if (code == "BLOCKED AU TRANSPORT") return "The DAW did not report stopped playback. Select the measurement track; to measure playback, use SOUND.";
        if (code == "BLOCKED AU POSITION") return "Stopped playhead position unavailable. Reselect the measurement track.";
        if (code == "BLOCKED AU RENDER CLOCK") return "DAW audio timing unavailable. Reselect the measurement track.";
        if (code == "BLOCKED AU FORMAT") return "Plug-in format mismatch. Check channel count and sample rate; wait for Start.";
        if (code == "BLOCKED VST CALLBACK SIZE CHANGING") return "Audio blocks are changing.\nDevice buffer is separate.\nKeep setup; Hypha will recheck.";
        if (code == "BLOCKED NATIVE FORMAT CHANGED") return "Audio format changed. Wait for Start, then press once.";
        if (code == "BLOCKED AU RECORDING OR BYPASS" || code == "BLOCKED AAX RECORDING OR BYPASS") return "Recording, bouncing or bypass active. End recording or bounce, turn off bypass and wait for Start.";
        if (code == "BLOCKED AU CLOCK PENDING") return "Checking steady audio processing. Keep the DAW stopped.";
        if (code == "BLOCKED PLUGIN INITIALISING") return "Preparing the plug-in to measure. Leave playback stopped and wait for Start.";
        if (code == "BLOCKED AU INITIALISING") return "Preparing AU measurement. Wait for Start.";
        if (code == "BLOCKED PLAYING") return "DAW is playing. Stop playback and wait for Start.";
        if (code == "BLOCKED AU LOGIC PLAYING") return "Logic is playing. Stop playback. Select an empty software instrument track with PRE then POST, not Stereo Out.";
        if (code == "BLOCKED AU HOST IDENTITY") return "DAW not identified. Check the AU plug-in in this project.";
        if (code == "BLOCKED AU SEPARATE PROCESS")
            return "PRE and POST are running separately. Open the measurement track and check that the selected PRE and POST are on that same track.";
        if (code == "BLOCKED LOGIC ROUTE") return "Logic: one empty software instrument track, not Stereo Out. PRE then POST; leave playback stopped and wait for Start.";
        if (code == "BLOCKED LOGIC DUPLICATE POST") return "Two POST instances share an identity. Use a fresh POST instance on the intended measurement track.";
        if (code == "BLOCKED LOGIC DUPLICATE PRE") return "Two PRE instances share an identity. Use a fresh PRE instance and select it on the intended measurement track.";
        if (code == "BLOCKED LOGIC PRE") return "PRE is not ready. Check the PRE on this track and end any other measurement.";
        if (code == "BLOCKED CONTROL") return "Not ready to measure yet. Keep playback stopped.\nIf a quiet test signal cannot pass, check gates, expanders or sleeping plug-ins.";
        if (code == "BLOCKED PENDING") return "Measurement status unverified. Wait for Start before another run.";
        return "Getting ready. Keep the DAW stopped.\nThe button turns on when ready.";
    }
    static constexpr const char* signalPlanNextStep (bool usablePlan, bool japanese) noexcept
    {
        if (usablePlan)
            return japanese ? u8"DAWを停止し、開始が有効になるまで待ちます"
                            : "Keep the DAW stopped. Wait for Start to become available.";
        return japanese ? u8"測定計画を選択し、DAWを停止します"
                        : "Choose a SIGNAL plan and stop the DAW.";
    }
    // この版の SIGNAL で測れる種類（計画を選ぶ前に左の欄へ出す）。
    static constexpr const char* families[] = { "LEVEL x FREQ", "LEVEL" };
    static juce::String displayFamily (juce::String name)
    {
        if (name == "LEVEL x FREQ")
            return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"レベル×周波数") : juce::String ("Level and frequency");
        if (name == "LEVEL" && i18n::current() != i18n::Language::japanese) return "Level";
        if (name == "CPU") return i18n::tr ("PRE to POST time"); // elapsed time, not a plug-in's CPU
        const auto key = "SIGNAL family: " + name;
        const auto localized = i18n::tr (key);
        return localized != key ? localized : name.replace ("LEVEL x FREQ", juce::String::fromUTF8 (u8"LEVEL × FREQ"));
    }
    MeasureLayout inventory (std::size_t rows) const
    {
        auto result = *this;
        // On a wide, single-result page, a guidance band must not send the last
        // category to a new page if all six readable rows fit in the unused pager space.
        const auto fullRail = rail.withBottom (controls.getBottom());
        const auto fitsSinglePage = rows == 6 && main.getWidth() >= 600
            && fullRail.getHeight() / 6 >= inventoryRowMinimum;
        result.inventoryPageSize = fitsSinglePage ? 6 : pageSize();
        if (rows <= std::size_t (result.inventoryPageSize)) result.rail = fullRail;
        result.main = main.withBottom (controls.getBottom());
        result.chart = result.main.reduced (42, 21);
        if (result.chart.getWidth() < 150 || result.chart.getHeight() < 52)
        {
            result.compactInventory = true;
            // A 100% page has just 30 px above the pager. Borrow the right
            // of the header, not the pager: 54 - 4 - 6 = 44 px for three lines.
            result.rail = result.rail.withLeft (result.rail.getRight() - 128);
            result.main = result.main.withRight (result.rail.getX() - 6);
            if (result.rail.getHeight() < inventoryRowMinimum)
            {
                result.rail = result.rail.withTop (header.getY());
                result.header = header.withRight (result.main.getRight());
            }
            result.chart = result.main.reduced (6, 16);
        }
        return result;
    }
    // Shared by the AUTO painter and its hit test. SIGNAL keeps its own geometry.
    static constexpr int inventoryRowMinimum = 4 + 6 + 12 + 15 + 12;
    bool compactInventory {};
    int inventoryPageSize {};
    Box categoryOverviewArea() const noexcept
    {
        const auto combined = main.getUnion (rail);
        // In compact AUTO the rail may start above main. Trim the union
        // to the header boundary, not to main's assumed top.
        return combined.withTrimmedTop (juce::jmax (0, header.getBottom() - combined.getY()));
    }
    bool drawsCategoryOverview() const noexcept
    {
        const auto combined = categoryOverviewArea();
        return (rail.getWidth() >= 80 && categoryOverviewFits (rail.getHeight()))
            || (combined.getWidth() >= 170 && combined.getHeight() >= 3 * minimumOverviewLine);
    }
    Box categoryRow (int index) const noexcept
    {
        if (categoryOverviewFits (rail.getHeight()))
            return rail.withY (rail.getY() + rail.getHeight() * index / categoryCount)
                .withHeight (rail.getHeight() / categoryCount);
        const auto all = categoryOverviewArea();
        const int w = all.getWidth() / 2, h = all.getHeight() / 3;
        return { all.getX() + w * (index % 2), all.getY() + h * (index / 2), w, h };
    }
    bool drawsInventory() const noexcept
    {
        return header.getHeight() >= 24 && header.getWidth() >= 128
            && main.getWidth() >= 128 && rail.getWidth() >= 112
            && rail.getHeight() / pageSize() >= inventoryRowMinimum;
    }
    bool keepsAutoInventoryUnderHeader (const MeasureLayout& before, std::size_t rows) const noexcept
    {
        if (rows == 0)
        {
            // Before a first result, the painter uses the category overview,
            // not the result-card threshold. Keep its first real cell below
            // the entire header, including its second line.
            const bool shows = drawsCategoryOverview();
            return (shows || ! before.drawsCategoryOverview())
                && (! shows || categoryRow (0).getY() >= header.getBottom());
        }
        const bool shows = drawsInventory();
        const auto count = juce::jmin (pageSize(), int (rows));
        // The compact no-band arrangement can borrow the right-hand side of
        // a shortened header. Do not switch into that arrangement merely
        // because a new reason band made a formerly clear inventory shorter.
        return (shows || ! before.drawsInventory())
            && (! shows || row (0, count).getY() >= header.getBottom());
    }
    bool drawsTerrain() const noexcept
    {
        return drawsInventory() && chart.getWidth() >= (compactInventory ? 116 : 150)
            && chart.getHeight() >= (compactInventory ? 28 : 52);
    }
    static const char* inventoryTitle (int i)
    {
        static const char* names[] = { "DELAY", "AMPLITUDE", "DYNAMICS", "DISTORTION", "STEREO", "LOUDNESS" };
        return names[i];
    }
    int pageSize() const noexcept
    {
        return inventoryPageSize ? inventoryPageSize : juce::jlimit (1, 6, rail.getHeight() / 56);
    }
    Box row (int index, int count) const noexcept
    {
        if (count <= 0 || index < 0 || index >= count) return {};
        return rail.withY (rail.getY() + (rail.getHeight() * index) / count)
                   .withHeight (rail.getHeight() / count).reduced (1, 2);
    }
    static Box content (Box body) { return body.reduced (8).withTrimmedTop (32); }
};
struct MeasurePresentation
{
    AutoSnapshot automatic;
    AutoMeasuredEta autoEta;
    current_item::ViewValue currentAutoItem;
    SignalSnapshot signal;
    int page {};
    juce::String pathState, disabledReason, shortReason, nextStartReason;
    bool autoBodyIncomplete = false, stoppedFamilyNotice = false; // message-thread presentation only
    bool muteNotice = false; // POST's mute notice is up: it has the button row, and says the test-signal heading itself
    bool noticeSaysHeading() const { return muteNotice && disabledReason == i18n::tr (MeasureLayout::blockText ("BLOCKED SIGNAL OUTPUT")); }
    int signalExtraFooter = 0; // extra control row reserved from the SIGNAL plan plot
    bool autoQuickPlan = true; // presentation of the selected next-run plan only
    int autoPlanMinutes = 0;   // the chosen list's planned time, until its first item gives a better one
    int autoChoiceWidth = 0, autoRunExtra = 0; // room in the action row: the AUTO list choice; what the button before it needs beyond its own place
    int resultsRoom = 0;       // room "View results" takes in the action row
    int checkingPhase = -1;    // turning mark beside a sentence that says Hypha is checking
    bool active() const noexcept
    {
        const auto stage = automatic.stage;
        return stage == SessionStage::measuring || stage == SessionStage::refining
            || stage == SessionStage::history || stage == SessionStage::preparing;
    }
    std::optional<Dot> terrainHover; // UI-only; never retained or sent with a plan.
    std::optional<PointId> terrainHoverPoint (const MeasureLayout&) const;
    void paintTerrainHover (juce::Graphics&, const MeasureLayout&) const;
    std::optional<PointId> hitTestResult (Dot, const MeasureLayout&) const;
    bool selectResult (PointId id)
    {
        if (const auto* point = automatic.lookup (id))
        {
            signal.selection = point->selection;
            signal.selection.locked = true;
            signal.viewingPlan = true;
            return true;
        }
        return false;
    }
};
namespace plot { juce::String stageLabel (SessionStage); }
// A small panel shows its six names over the whole body before a first result.
// The guidance then takes one short header line instead of covering half of them.
inline bool briefReasonOnHeader (const MeasurePresentation& view, const MeasureLayout& layout) noexcept
{
    return layout.compactInventory && view.shortReason.isNotEmpty() && view.automatic.rows.empty()
        && ! view.active() && ! categoryOverviewFits (layout.rail.getHeight());
}
void paintAuto (juce::Graphics&, const presentation::Context&, const MeasurePresentation&, const MeasureLayout&, bool resultCanBeSaved);
bool paintSeries (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&);
void paintSignal (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&, const juce::String&, int reservedHeader, int extraFooter, bool stoppedFamilyNotice);
}
