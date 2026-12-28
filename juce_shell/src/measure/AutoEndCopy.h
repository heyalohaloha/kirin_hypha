#pragma once
#include "../signal/ProductWaitCause.h"
#include <juce_core/juce_core.h>

// The two lines under a partial AUTO list: why it stopped, and what to press.
// The button is always named with the words on it at that moment. Wording only;
// nothing is decided from it.
namespace hypha::measure_face
{
enum class AutoEndKind { userStop, audioGap, unfinished, lateDaw, captureLost, chainSounds, screenStall, timing, silence, transport, setup, preSide, signal, unknown, lastUnread, expired, detachedSide, changedPair, changedAudio, reloadedProject, changedRecipe, noReturn, mutedElsewhere, audioRestarted, waitExpired, delayChanged, tooLoud };

constexpr AutoEndKind autoEndKind (signal_product::wait_cause::Cause cause) noexcept
{
    using Cause = signal_product::wait_cause::Cause;
    switch (cause)
    {
        case Cause::userStop: return AutoEndKind::userStop;
        case Cause::receiptGap: case Cause::callbackGap: case Cause::observingGap: case Cause::bodyCallbackGap:
        case Cause::renderClock: case Cause::reentry: case Cause::passiveUnstable:
            return AutoEndKind::audioGap;
        case Cause::takeLimit: return AutoEndKind::unfinished;
        case Cause::preWithheld: return AutoEndKind::lateDaw;
        case Cause::captureLost: case Cause::captureInvalid: return AutoEndKind::captureLost;
        case Cause::chainSounds: return AutoEndKind::chainSounds;
        case Cause::evidenceStale: case Cause::serviceGap: return AutoEndKind::screenStall;
        // Nobody pressed within the 3 minutes an offer lives. Nothing failed.
        case Cause::bodyExpired: return AutoEndKind::waitExpired;
        case Cause::startExpired: case Cause::continuationExpired:
            return AutoEndKind::timing;
        case Cause::witness: case Cause::continuity: case Cause::bodyWitness: case Cause::observingInput:
            return AutoEndKind::silence;
        case Cause::passivePlaying: case Cause::passiveOffline: case Cause::passiveRecordOrBypass:
        case Cause::offlineRender:
            return AutoEndKind::transport;
        case Cause::ownerExpired: return AutoEndKind::expired;
        case Cause::detached: case Cause::ownerClosed: case Cause::destroyed: return AutoEndKind::detachedSide;
        case Cause::peersChanged: case Cause::pairChanged: return AutoEndKind::changedPair;
        case Cause::formatChange: return AutoEndKind::changedAudio;
        case Cause::stateRestored: return AutoEndKind::reloadedProject;
        case Cause::modeChanged: case Cause::planChanged: return AutoEndKind::changedRecipe;
        case Cause::noAudioPath: return AutoEndKind::noReturn;
        case Cause::hostChanged: case Cause::released: return AutoEndKind::audioRestarted;
        case Cause::blockShape: case Cause::requestChanged:
        case Cause::passiveShape: return AutoEndKind::setup;
        case Cause::preSide: case Cause::preRejected: case Cause::preNotReady: return AutoEndKind::preSide;
        case Cause::signalNotReturned: return AutoEndKind::signal;
        case Cause::returnTooLoud: return AutoEndKind::tooLoud;
        case Cause::delayChanged: return AutoEndKind::delayChanged;
        case Cause::tooManyMuted: return AutoEndKind::mutedElsewhere;
        case Cause::measurementRejected: return AutoEndKind::lastUnread;
        case Cause::none: case Cause::nextStage: case Cause::pressRefused: case Cause::continuationLost:
        case Cause::postReturnedFirst: case Cause::qualificationFailed:
            break;
    }
    return AutoEndKind::unknown;
}

// What to look at before the press, ahead of the button's name. Empty: just press.
inline juce::String autoEndCheckFirst (AutoEndKind kind, bool japanese)
{
    const auto say = [japanese] (const char* ja, const char* en)
    { return japanese ? juce::String::fromUTF8 (ja) : juce::String (en); };
    switch (kind)
    {
        case AutoEndKind::silence: return say (u8"無音を確認して、", "Check for silence, then ");
        case AutoEndKind::transport: return say (u8"再生と録音を停止して、", "Stop playback and recording, then ");
        case AutoEndKind::setup: case AutoEndKind::preSide:
            return say (u8"PREとPOSTを確認して、", "Check PRE and POST, then ");
        case AutoEndKind::chainSounds:
            return say (u8"間のプラグインのNOISE・ANALOGや長い残響を切ってから、",
                        "Turn off NOISE, ANALOG or long reverb between PRE and POST, then ");
        case AutoEndKind::mutedElsewhere:
            return say (u8"新しいPOSTを1つ挿し、通常の出力に戻っていることを確認してから、", "Add one new POST and confirm normal output, then ");
        case AutoEndKind::signal: case AutoEndKind::delayChanged: case AutoEndKind::tooLoud:
            return say (u8"PREとPOSTの間を確認して、", "Check what is between PRE and POST, then ");
        default: return {};
    }
}

// Empty for the user's own Stop; never empty otherwise.
inline juce::String autoEndReason (AutoEndKind kind, bool japanese, unsigned channels = 0)
{
    const auto say = [japanese] (const char* ja, const char* en)
    { return japanese ? juce::String::fromUTF8 (ja) : juce::String (en); };
    switch (kind)
    {
        case AutoEndKind::userStop: return {};
        case AutoEndKind::waitExpired: return say (u8"3分たったので、確認を最初からにします。", "3 minutes passed, so the checks start over.");
        case AutoEndKind::audioGap: return say (u8"音の処理が一瞬途切れたため、測定を停止しました。", "Audio processing broke off briefly, so measuring stopped.");
        case AutoEndKind::unfinished: return say (u8"1つの測定が終わらなかったため、測定を停止しました。", "One measurement did not finish, so measuring stopped.");
        case AutoEndKind::lateDaw: return say (u8"DAWの処理が遅れて、PREが試験の音を停止しました。", "The DAW ran late, so PRE stopped the test sound.");
        case AutoEndKind::captureLost: return say (u8"戻った音の読み取りが途切れたため、測定を停止しました。", "Reading the returned sound broke off, so measuring stopped.");
        case AutoEndKind::chainSounds: return say (u8"PREとPOSTの間の音が静かにならないため、測定を停止しました。", "The sound between PRE and POST did not fall quiet, so measuring stopped.");
        case AutoEndKind::screenStall: return say (u8"測定に必要な確認が時間内に更新されなかったため、測定を停止しました。", "Measurement stopped: a required check was not updated in time.");
        case AutoEndKind::timing: return say (u8"時間内に次へ進めなかったため、測定を停止しました。", "The next step did not happen in time, so measuring stopped.");
        case AutoEndKind::silence: return say (u8"無音を確認できなくなったため、測定を停止しました。", "Silence could no longer be confirmed, so measuring stopped.");
        case AutoEndKind::transport: return say (u8"再生・録音・書き出し・バイパスのため、測定を停止しました。", "Playback, recording, export or bypass stopped the measurement.");
        case AutoEndKind::setup: return say (u8"測定を続けるための条件を確認できなくなりました。", "The conditions needed to continue measuring could no longer be confirmed.");
        case AutoEndKind::expired: return say (u8"測定の状態の更新が10秒止まったため、測定を停止しました。", "The measurement state stopped updating for 10 seconds, so measuring stopped.");
        case AutoEndKind::detachedSide: return say (u8"PREまたはPOSTとの接続が外れたため、測定を停止しました。", "PRE or POST disconnected, so measuring stopped.");
        case AutoEndKind::changedPair: return say (u8"PREとPOSTの組が変わったため、測定を停止しました。", "The PRE and POST pair changed, so measuring stopped.");
        case AutoEndKind::changedAudio: return say (u8"DAWの音声形式が変わったため、測定を停止しました。", "The DAW audio format changed, so measuring stopped.");
        case AutoEndKind::reloadedProject: return say (u8"プロジェクトの状態が再読み込みされたため、測定を停止しました。", "The project state was reloaded, so measuring stopped.");
        case AutoEndKind::changedRecipe: return say (u8"測定内容が変わったため、測定を停止しました。", "The measurement selection changed, so measuring stopped.");
        case AutoEndKind::noReturn: return say (u8"POSTに音が届いていることを確認できなくなり、測定を停止しました。", "Audio could no longer be confirmed at POST, so measuring stopped.");
        case AutoEndKind::preSide: return say (u8"PREの側で測定が止まりました。", "Measuring stopped on the PRE side.");
        case AutoEndKind::delayChanged: return say (u8"プラグインの遅延が途中で変わったため、測定を停止しました。", "The plug-in's delay changed during the measurement, so it stopped.");
        case AutoEndKind::tooLoud: return say (u8"戻った音が送った音より20 dB以上大きいため、測定を停止しました。", "The returned sound was 20 dB or more louder than the sent one, so measuring stopped.");
        case AutoEndKind::signal:
            if (channels == 1) return say (u8"左の音が戻ってこないため、測定を停止しました。", "The left channel did not come back, so measuring stopped.");
            if (channels == 2) return say (u8"右の音が戻ってこないため、測定を停止しました。", "The right channel did not come back, so measuring stopped.");
            if (channels == 3) return say (u8"音が戻ってこないため、測定を停止しました。", "The test sound did not come back, so measuring stopped.");
            return say (u8"測定の信号を正しく受け取れず、測定を停止しました。", "The test signal did not come back as expected, so measuring stopped.");
        case AutoEndKind::mutedElsewhere: return say (u8"前の測定の消音が残っているため、測定を停止しました。", "Measurement stopped: earlier tests still mute the output.");
        // The code cannot tell why the DAW handed over new audio (device closed and
        // opened again, a changed setting, ...), so it says "may have".
        case AutoEndKind::audioRestarted: return say (u8"DAWが音声処理を再準備した可能性があるため、測定を停止しました。", "The DAW may have restarted its audio, so measuring stopped.");
        case AutoEndKind::lastUnread: return say (u8"最後の結果を読み取れなかったため、測定を停止しました。", "The last result could not be read, so measuring stopped.");
        case AutoEndKind::unknown: break;
    }
    return say (u8"測定が止まりました。原因を特定できませんでした。", "Measuring stopped. The cause could not be identified.");
}

// After the reason a list stopped for: only the check press that followed did not go through.
inline juce::String autoEndCheckRefused (bool japanese)
{
    const auto say = [japanese] (const char* ja, const char* en)
    { return japanese ? juce::String::fromUTF8 (ja) : juce::String (en); };
    return say (u8"直前の確認は受け付けられませんでした。", "The last check did not go through.");
}

// The compact inventory and the full reason use the same end kind.
inline juce::String autoEndShortReason (AutoEndKind kind, bool japanese, unsigned channels = 0)
{
    if (kind == AutoEndKind::screenStall)
        return japanese ? juce::String::fromUTF8 (u8"確認が更新されず停止") : juce::String ("Check not updated");
    const auto say = [japanese] (const char* ja, const char* en)
    { return japanese ? juce::String::fromUTF8 (ja) : juce::String (en); };
    switch (kind)
    {
        case AutoEndKind::userStop: return {};
        case AutoEndKind::waitExpired: return say (u8"3分たち、確認は最初から", "Checks start over");
        case AutoEndKind::audioGap: return say (u8"音声処理が途切れました", "Audio processing gap");
        case AutoEndKind::unfinished: return say (u8"測定が完了しませんでした", "Measurement unfinished");
        case AutoEndKind::lateDaw: return say (u8"DAWの処理が遅れました", "DAW processing late");
        case AutoEndKind::captureLost: return say (u8"戻り音の読み取り中断", "Returned audio lost");
        case AutoEndKind::chainSounds: return say (u8"経路の音が残っています", "Sound remains in chain");
        case AutoEndKind::timing: return say (u8"制限時間を超えました", "Time limit reached");
        case AutoEndKind::silence: return say (u8"無音を確認できません", "Silence unconfirmed");
        case AutoEndKind::transport: return say (u8"再生等により停止", "Playback or render");
        case AutoEndKind::setup: return say (u8"測定条件を再確認", "Check measurement setup");
        case AutoEndKind::expired: return say (u8"測定状態が更新されません", "State update expired");
        case AutoEndKind::detachedSide: return say (u8"PRE・POSTの接続が外れました", "PRE/POST disconnected");
        case AutoEndKind::changedPair: return say (u8"PRE・POSTの組が変わりました", "PRE/POST pair changed");
        case AutoEndKind::changedAudio: return say (u8"音声形式が変わりました", "Audio format changed");
        case AutoEndKind::reloadedProject: return say (u8"プロジェクトの再読込", "Project reloaded");
        case AutoEndKind::changedRecipe: return say (u8"測定内容が変わりました", "Measurement changed");
        case AutoEndKind::noReturn: return say (u8"POSTへの音声到達が未確認", "POST audio unconfirmed");
        case AutoEndKind::preSide: return say (u8"PRE側で停止しました", "PRE side stopped");
        case AutoEndKind::delayChanged: return say (u8"プラグインの遅延が変わりました", "Plug-in delay changed");
        case AutoEndKind::tooLoud: return say (u8"戻り音が大きすぎます", "Returned sound too loud");
        case AutoEndKind::signal:
            if (channels == 1) return say (u8"左の音が戻りません", "Left sound missing");
            if (channels == 2) return say (u8"右の音が戻りません", "Right sound missing");
            if (channels == 3) return say (u8"音が戻りません", "No sound returned");
            return say (u8"測定信号の戻りを確認できません", "Test signal unconfirmed");
        case AutoEndKind::mutedElsewhere: return say (u8"前の測定の消音が残っています", "Earlier tests mute output");
        case AutoEndKind::lastUnread: return say (u8"最後の結果を読めません", "Last result not read");
        case AutoEndKind::unknown: return say (u8"停止理由を特定できません", "Stop cause unknown");
        case AutoEndKind::screenStall: break; // handled above
    }
    return autoEndReason (kind, japanese, channels);
}

// `button` is the text on the AUTO button now (it says itself when it continues the list).
// While it cannot be pressed, the current block (`why`) is the next thing to do.
inline juce::String autoEndNextStep (AutoEndKind kind, bool japanese, const juce::String& button,
                                     bool ready, const juce::String& why, bool onRelease,
                                     bool resumable = false)
{
    // Only a list the engine offers to continue is said to continue, whatever stopped it.
    if (resumable && ! onRelease && kind != AutoEndKind::userStop && (ready || why.isEmpty())
        && ! (kind == AutoEndKind::mutedElsewhere && ! ready))
    {
        const auto first = autoEndCheckFirst (kind, japanese);
        if (japanese)
            return ready ? first + juce::String::fromUTF8 (u8"「") + button + juce::String::fromUTF8 (u8"」を押すと、続きから測定できます。")
                         : juce::String::fromUTF8 (u8"「") + button + juce::String::fromUTF8 (u8"」が押せるようになると、続きから測定できます。");
        return ready ? (first.isEmpty() ? juce::String ("Press ") : first + "press ") + "\"" + button + "\" to continue from here."
                     : "You can continue from here once \"" + button + "\" can be pressed.";
    }
    if (kind == AutoEndKind::screenStall)
    {
        // Keep the real release requirement; do not invite a disabled press.
        const auto quoted = japanese ? juce::String::fromUTF8 (u8"「") + button + juce::String::fromUTF8 (u8"」") : "\"" + button + "\"";
        if (onRelease)
            return japanese ? juce::String::fromUTF8 (u8"DAWを再生するか消音表示を押して出力を戻し、") + quoted + juce::String::fromUTF8 (u8"を押します。")
                            : "Play DAW or press mute notice, then press " + quoted + ".";
        if (! ready)
            return japanese ? quoted + juce::String::fromUTF8 (u8"が押せるまで待ちます。")
                            : "Wait until " + quoted + " can be pressed.";
        return japanese ? quoted + juce::String::fromUTF8 (u8"を押します。") : "Press " + quoted + ".";
    }
    // Its own mute is one of too many: only a new POST ends them all at once.
    if (kind == AutoEndKind::mutedElsewhere && (onRelease || ! ready))
        return japanese ? juce::String::fromUTF8 ("新しいPOSTを1つ挿し、その消音の表示を1回押すと、続きから測定できます。")
                        : juce::String ("Insert one new POST and press its mute notice once, then continue from here.");
    // POST is still held: the list continues once the output is back.
    if (onRelease && kind == AutoEndKind::chainSounds)
        return japanese ? juce::String::fromUTF8 ("間のプラグインのNOISE・ANALOGや長い残響を切り、DAWを再生するか消音の表示を押すと、続きから測定できます。")
                        : juce::String ("Turn off NOISE, ANALOG or long reverb between PRE and POST, then play the DAW or press the mute notice.");
    if (onRelease)
        return japanese ? juce::String::fromUTF8 ("DAWを再生するか、消音の表示を1回押すと、続きから測定できます。")
                        : juce::String ("Play the DAW or press the mute notice once, then continue from here.");
    if (kind == AutoEndKind::userStop) return {};
    if (! ready && why.isNotEmpty()) return why;
    const auto say = [] (const char* ja) { return juce::String::fromUTF8 (ja); };
    const auto quoted = japanese ? say (u8"「") + button + say (u8"」") : "\"" + button + "\"";
    if (! ready)
        return japanese ? quoted + say (u8"が押せるまで待ちます。") : "Wait until " + quoted + " can be pressed.";
    const auto first = autoEndCheckFirst (kind, japanese);
    if (japanese) return first + quoted + say (u8"を押します。");
    return (first.isEmpty() ? juce::String ("Press ") : first + "press ") + quoted + ".";
}

// Waits that name no cause of their own: after a stop, the button is what to wait for.
inline bool namesNoCause (const juce::String& code)
{ return code == "BLOCKED CONTROL" || code == "BLOCKED ADMISSION" || code == "BLOCKED PENDING"; }

// SIGNAL: why the take stopped, then the next thing the plan page already asks for.
inline juce::String signalStopGuidance (unsigned cause, unsigned channels, bool japanese, const juce::String& next)
{
    const auto reason = autoEndReason (autoEndKind (static_cast<signal_product::wait_cause::Cause> (cause)), japanese, channels);
    return reason.isEmpty() ? next : reason + "\n" + next;
}
}
