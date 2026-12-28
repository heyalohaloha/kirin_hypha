#include "HyphaDisplayNumber.h"
#include "HyphaDialog.h"
#include "HyphaLiveBlindComponent.h"
#include "HyphaBlindImageSheet.h"
#include "HyphaCapturePngFile.h"
#include "HyphaLiveCompareRecoveryText.h"
#include "HyphaPairingLoopText.h"
#include <cmath>

namespace hypha::live_blind_ui
{
using Stage = live_compare::BlindStage;

juce::String resultNote (const live_compare::LiveBlindStatus& current)
{
    juce::String note;
    if (current.trial.usedPostFallback)
        note = current.candidate ? "Chain audio was used briefly"
             : ! current.trial.fallbackForCeiling ? "POST was used briefly when timing was unavailable"
             : ! current.trial.fallbackForTiming ? "POST played where PRE went over the ceiling"
             : "POST played for timing and the PRE ceiling";
    // INV-LC10: PRE kept its clock position; after REVEAL the estimate is told as a possibility, after
    // any POST that really stood in (both facts, that one first).
    if (current.contentNoticeMs != 0.0)
        note = (current.trial.usedPostFallback ? note + " / " : juce::String())
            + (current.candidate ? "Audio estimate: A may have been " : "Audio estimate: PRE may have been ")
            + hypha::display_number::fixedAscii (std::fabs (current.contentNoticeMs), 2) + " ms off";
    if (current.trial.timingNotRelistened)
        note += (note.isNotEmpty() ? juce::String (" / ") : juce::String()) + "Heard before re-listening at the confirmed timing";
    return note;
}

blind_ui::Screen screenFor (const live_compare::LiveBlindStatus& current, bool playing, float actualPost, bool repeatingAudio,
                            Guess guess)
{
    blind_ui::Screen screen;
    const bool live = current.stage == Stage::active && !current.trial.invalidated;
    const bool revealed = live && current.trial.revealed;
    const bool finishing = current.stage == Stage::finishing;
    const bool failed = current.stage == Stage::failed;
    const bool stopped = current.stage == Stage::invalidated || current.trial.invalidated;
    const auto guidance = live_compare_ui::blindRecovery (current, stopped, revealed && !playing);
    // INV-LC10: after REVEAL a standing content notice gives way to RESULT, which states its amount.
    const bool noticeOnly = ! stopped && current.contentHeld
        && juce::String (guidance.instruction) == live_compare_ui::chainDelayNotice();
    screen.guidanceShown = ! failed && (stopped || (current.prolongedWait && ! (revealed && noticeOnly && current.contentNoticeMs != 0.0)));
    screen.cause = screen.guidanceShown && !current.signalWait
        ? (!stopped && !current.candidate && guidance.reason == live_compare::RecoveryReason::notWritten
            ? live_compare_ui::preProcessingCause : live_compare_ui::cause (guidance.reason)) : "";
    screen.recovery = screen.guidanceShown ? guidance.instruction : "";
    if (live) blind_ui::keepStoppedGuidanceRows (screen);
    screen.title = revealed ? "BLIND RESULT" : "LIVE BLIND";
    const auto returnDb = actualPost > 0.0f ? -20.0 * std::log10 (actualPost) : 0.0;
    const juce::String normalLevel = "END restores normal level";
    // A lower level always says why: BLIND matched on the quieter side so nothing goes over the ceiling.
    const juce::String loweredLevel = "Lowered " + hypha::display_number::fixedAscii (returnDb, 1) + " dB to avoid clipping; END restores it";
    juce::String instruction, explanation = returnDb > 0.05 ? loweredLevel : normalLevel;
    if (failed)
        instruction = current.waiting == live_compare::MatchFailure::outOfRange ? "MATCH over 24 dB. END, then check levels"
            : current.waiting == live_compare::MatchFailure::notProven ? "Timing unknown. END, then BLIND"
            : current.waiting == live_compare::MatchFailure::tooShort ? "No MATCH: play at least 3 seconds"
            : current.waiting == live_compare::MatchFailure::notEnoughSignal
                ? "Weak signal. END, then play louder audio" : "MATCH failed; END, then start again";
    else if (stopped)
    {
        instruction = current.reason == live_compare::RecoveryReason::outputTaken
            ? "Blind stopped; output released" : "Blind stopped; POST output";
    }
    else if (finishing)
    {
        instruction = playing ? "Returning to normal level" : "Return waiting for audio";
        // END is already pressed (and unlit): say what is happening, not what pressing it would do.
        explanation = returnDb > 0.05 ? "Output returns +" + hypha::display_number::fixedAscii (returnDb, 1) + " dB"
                                      : juce::String ("Output returns to normal level");
    }
    else if (current.stage == Stage::approval)
    {
        instruction = current.candidate ? "Lower B to match levels?" : "Lower POST to match levels?";
        explanation = "Lower " + hypha::display_number::fixedAscii (std::abs (current.lowerPostDb), 1)
            + " dB; END returns the same amount";
    }
    else if (revealed)
        instruction = "Sources revealed; keep comparing";
    else if (live)
        instruction = current.trial.played == 3 && current.trial.creditCoherent && !current.trial.needsRelisten
            ? "Reveal the sources when ready" : "Try both sources while playing";
    else
        instruction = "";
    if (const auto note = revealed ? resultNote (current) : juce::String(); note.isNotEmpty())
    {
        instruction = note;
        screen.preferenceResultNote = note; // the RESULT stays beside the stopped guidance, also without a count or a gain
    }
    if (current.candidate && current.stage == Stage::preparing && current.matchSecondsRemaining > 0)
    {
        instruction = "MATCH: " + juce::String (current.matchSecondsRemaining) + " s remaining";
        if (current.signalWait) screen.guidanceShown = false;
    }
    screen.instruction = screen.guidanceShown ? juce::String() : instruction;
    if (live) screen.unguidedInstruction = instruction;
    // One sentence: END says once what it gives back, the level and then the A to B chain.
    if (current.candidate && finishing)
        explanation += " and restores the A to B chain";
    else if (current.candidate)
        explanation += explanation == normalLevel || explanation == loweredLevel
            ? " and the A to B chain" : " and restores the A to B chain";
    screen.detail = screen.endExplanation = explanation;
    // The rise on END is named before anything else (INV-LC14).
    if (live && !revealed && repeatingAudio)
    {
        screen.trialNotice = "Repeated audio: position checked each time";
        if (! (returnDb > 0.05)) screen.detail = screen.trialNotice;
    }
    // INV-LC28: the same words for both sources; PRE kept playing at its clock position. A lowered
    // level keeps its own line (named first), so the label takes the plain guidance line instead.
    if (live && (current.contentUnmeasured || current.contentNotRemeasured || current.contentUnapplied))
    {
        const auto label = current.contentUnmeasured
            ? juce::String (live_compare_ui::unmeasuredNotice()) + " / " + live_compare_ui::chainDelayNotice()
            : current.contentUnapplied ? juce::String (live_compare_ui::unappliedNotice())
            : juce::String (live_compare_ui::notRemeasuredNotice());
        if (screen.trialNotice.isNotEmpty()) screen.trialNotice += "\n";
        screen.trialNotice += label;
        if (! (returnDb > 0.05)) screen.detail = label;
        else if (! revealed || instruction == "Sources revealed; keep comparing")
        {
            screen.unguidedInstruction = label;
            if (! screen.guidanceShown) screen.instruction = label;
        }
    }
    const char* firstA = current.candidate ? "1: A" : "1: PRE";
    const char* firstB = current.candidate ? "1: B" : "1: POST";
    const char* secondA = current.candidate ? "2: A" : "2: PRE";
    const char* secondB = current.candidate ? "2: B" : "2: POST";
    screen.sourceOne = revealed ? (current.trial.firstPre ? firstA : firstB) : "SOURCE 1";
    screen.sourceTwo = revealed ? (current.trial.firstPre ? secondB : secondA) : "SOURCE 2";
    screen.sourceOneEnabled = screen.sourceTwoEnabled = live;
    // Only while the sources are being prepared; a stopped Blind says why in its guidance lines.
    screen.sourceReason = ! live && (current.stage == Stage::preparing || current.stage == Stage::settling)
        ? juce::String ("Preparing the sources") : juce::String();
    // Before the first source is ready the two buttons stand unlit, so the screen is not END alone.
    screen.sourcesShown = live || (! screen.guidanceShown && (current.stage == Stage::preparing || current.stage == Stage::settling));
    screen.audible = current.trial.selected; // selected button, not an audio receipt
    screen.revealShown = live && ! revealed;
    screen.revealEnabled = current.trial.played == 3 && current.trial.creditCoherent && !current.trial.needsRelisten
        && (! guess.asked || guess.answer == 1 || guess.answer == 2);
    if (guess.asked) screen.revealTitle = "Reveal the sources after choosing an answer";
    // Keep an earned REVEAL reachable; ALIGN OFF only replaces an unavailable action.
    screen.alignOffShown = !failed && !stopped && !finishing && current.prolongedWait
        && guidance.reason == live_compare::RecoveryReason::contentAmbiguous
        && !(screen.revealShown && current.trial.played == 3);
    screen.approveShown = current.stage == Stage::approval && !current.compensationOff;
    screen.approveTitle = current.candidate ? "Lower B and begin Blind" : "Lower POST and begin Blind";
    screen.approveDescription = explanation;
    screen.endEnabled = ! finishing;
    screen.endTitle = current.candidate ? "End A/B and restore the chain" : "End and restore normal level";
    // GUESS: the same question and answers for both assignments until REVEAL; then the outcome.
    if (guess.asked && live && (! revealed || guess.answer != 0))
    {
        screen.guessShown = true;
        screen.guessOpen = !revealed && current.trial.creditCoherent && !current.trial.needsRelisten;
        screen.guessAnswer = guess.answer;
        screen.guessQuestion = current.candidate ? "Which one is B?" : "Which one is POST?";
        screen.guessRight = revealed && guess.answer == sourceOfB (current.trial);
        if (revealed) screen.guessOutcome = juce::String::fromUTF8 (screen.guessRight ? u8"— right" : u8"— not this time");
    }
    screen.saveImageShown = revealed;
    if (revealed) screen.resultRetention = "To keep this result, choose SAVE IMAGE before END.";
    return screen;
}

Component::Component() : blind_ui::ScreenComponent ("live-blind"), preferences (blind_image::preferenceFile()),
                         sheet (std::make_unique<blind_image::Sheet> ("live-blind"))
{
    addChildComponent (*sheet);
    onGuess = [this] (int source)
    {
        if (memory->activeRounds > 1) { choosePreference (source); return; }
        if (! screen().guessOpen || (source != 1 && source != 2)) return;  // the answer is fixed at REVEAL
        const auto fresh = onPreferenceStatus ? onPreferenceStatus() : current;
        if (fresh.stage != Stage::active || fresh.generation != current.generation || fresh.trial.epoch != current.trial.epoch
            || !fresh.trial.active || fresh.trial.revealed || fresh.trial.invalidated || !fresh.trial.creditCoherent || fresh.trial.needsRelisten
            || !(fresh.trial.answerPosition == current.trial.answerPosition)) return;
        memory->answer = source;
        memory->answerGeneration = fresh.generation;
        memory->answerEpoch = fresh.trial.epoch;
        memory->answerPosition = fresh.trial.answerPosition;
        show();
    };
    onRounds = [this] (int value) {
        if (setPreferenceRounds (value) && onPreferenceRoundsChanged) onPreferenceRoundsChanged (rounds);
    };
    onSaveImage = [this] { openImageSheet(); };
    sheet->onSave = [this] { chooseImageFile(); };
    sheet->onBack = [this] { closeImageSheet(); };
}

Component::~Component()
{
    chooser.reset();
    // The editor can close with this result still shown. Do not invoke its
    // parent-owned result validator during component destruction.
    if (sheet->isVisible() && current.generation == imageGeneration && current.trial.epoch == imageEpoch
        && current.stage == Stage::active && current.trial.revealed && ! current.trial.invalidated) rememberNames();
}

bool Component::imageSheetOpen() const noexcept { return sheet->isVisible(); }

void Component::setState (const live_compare::LiveBlindStatus& next, bool hostPlaying, float postActual, bool repeatingAudio)
{
    // A new trial starts without an answer and without the last trial's image; a RESULT that ended (its pair,
    // owner, format or gain lost) takes its sheet and the save window with it.
    if (next.generation != current.generation || next.trial.epoch != current.trial.epoch
        || next.stage != Stage::active || next.trial.invalidated || ! next.trial.revealed)
        dismissImageSheet (false); // retirement is not a user Back/Save for the old result
    const bool startsTrial = next.stage == Stage::active && !next.trial.invalidated && !next.trial.revealed
        && (current.stage != Stage::active || current.trial.invalidated || current.generation != next.generation);
    // A reopened window continues the trial the plugin kept, and only that one.
    if (std::exchange (memoryAdopted, false) && !memory->holds (next.generation, next.trial.epoch)) resetPreference();
    current = next;
    if (startsTrial && !preferenceBusy && !memory->holds (next.generation, next.trial.epoch)) { resetPreference(); memory->activeRounds = rounds;
        memory->generation = current.generation; memory->epoch = current.trial.epoch;
        memory->preferenceNameA = blind_image::rememberedName(preferences,current.candidate,false);
        memory->preferenceNameB = blind_image::rememberedName(preferences,current.candidate,true); }
    playing = hostPlaying;
    actualPost = postActual;
    repeating = repeatingAudio;
    if (!preferenceBusy)
    {
        refreshPreference();
        startNextAssignment();
        refreshPreference();
    }
    show();
}

void Component::setGuessing (bool on)
{
    guessOn = on;
    show();
}

void Component::show()
{
    if (current.generation != memory->answerGeneration || current.trial.epoch != memory->answerEpoch) memory->answer = 0;
    auto displayed = current;
    if (memory->activeRounds != 0 && displayed.trial.revealed && memory->preference.answered() > 0) {
        displayed.trial.usedPostFallback |= memory->preferenceFallback;
        displayed.trial.fallbackForTiming |= memory->preferenceTimingFallback;
        displayed.trial.fallbackForCeiling |= memory->preferenceCeilingFallback;
        displayed.trial.timingNotRelistened |= memory->preferenceTimingNotRelistened;
        displayed.contentNoticeMs = shownContentNoticeMs();
    }
    auto next = screenFor (displayed, playing, actualPost, repeating, { memory->activeRounds <= 1 && guessOn, memory->guessAt (displayed) });
    if (memory->activeRounds != 0) decoratePreference (next);
    if (displayed.trial.revealed && displayed.stage == live_compare::BlindStage::active && !displayed.trial.invalidated)
    {
        blind_image::Facts caption;
        if (memory->activeRounds > 1) caption.preference = memory->preference.summary();
        caption.note = resultNote (displayed);
        next.resultCaption = blind_image::closingText (caption);
        if (next.guessShown && next.preferenceResultText.isEmpty() && next.matchedGainText.isEmpty())
            next.detail = next.resultCaption + (next.detail.isNotEmpty() ? juce::String ("\n") + next.detail : juce::String());
    }
    setScreen (next);
}

blind_image::Facts Component::resultFacts() const
{
    blind_image::Facts facts;
    facts.candidate = current.candidate;
    facts.showAssignment = current.trial.revealed && (memory->activeRounds <= 1 || currentRoundAnswered());
    facts.firstPre = facts.showAssignment && current.trial.firstPre;
    facts.selected = current.trial.selected;
    facts.guess = guessOn && current.trial.revealed ? memory->guessAt (current) : 0;
    facts.loweredDb = actualPost > 0.0f ? -20.0 * std::log10 (actualPost) : 0.0;
    auto noted = current;
    if (memory->activeRounds != 0 && current.trial.revealed && memory->preference.phase() == blind_preference::Phase::revealed) {
        facts.preference = memory->preference.summary();
        noted.trial.usedPostFallback |= memory->preferenceFallback;
        noted.trial.fallbackForTiming |= memory->preferenceTimingFallback;
        noted.trial.fallbackForCeiling |= memory->preferenceCeilingFallback;
        noted.trial.timingNotRelistened |= memory->preferenceTimingNotRelistened;
        noted.contentNoticeMs = shownContentNoticeMs();
    }
    facts.note = resultNote (noted);
    facts.nameA = blind_image::rememberedName (preferences, current.candidate, false);
    facts.nameB = blind_image::rememberedName (preferences, current.candidate, true);
    return facts;
}

void Component::openImageSheet()
{
    if (! screen().saveImageShown) return;
    ++imageOpening;
    imageGeneration = current.generation;
    imageEpoch = current.trial.epoch;
    imageHeld = memory->holds (current.generation, current.trial.epoch);
    sheet->open (resultFacts());
    sheet->setBounds (getLocalBounds());
    sheet->setVisible (true);
    sheet->toFront (false);
    setCovered (true);
    if (sheet->isShowing()) sheet->nameField (false).grabKeyboardFocus();
}

bool Component::rememberNames()
{
    const auto facts = sheet->facts();
    const auto a = blind_image::rememberName (preferences, facts.candidate, false, sheet->nameField (false).getText());
    const auto b = blind_image::rememberName (preferences, facts.candidate, true, sheet->nameField (true).getText());
    if (a && b) { memory->preferenceNameA = facts.nameA; memory->preferenceNameB = facts.nameB; show(); }
    return a && b;
}

void Component::closeImageSheet() { dismissImageSheet (true); }

void Component::dismissImageSheet (bool userClosed)
{
    if (! sheet->isVisible()) return;
    const bool ownsResult = userClosed && imageOpeningStands (imageOpening);
    if (ownsResult) namesRemembered = rememberNames();
    sheet->setVisible (false); // invalidate the native callback before destroying the chooser
    chooser.reset();
    setCovered (false);
    if (ownsResult && ! namesRemembered) setActionNotice ("Names could not be remembered");
    if (ownsResult && focusResultSaveOrEnd()) return;
    // Retiring a trial must never move focus. An explicit Back/Escape can
    // restore it to this visible screen without saving stale result names.
    if (auto* peer = getPeer(); userClosed && isShowing() && peer && peer->isFocused())
        if (juce::Component::getCurrentlyFocusedComponent() == nullptr) grabKeyboardFocus();
}

void Component::chooseImageFile()
{
    const auto name = "Hypha-BLIND-RESULT-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".png";
    chooser = std::make_unique<juce::FileChooser> (i18n::tr ("Save the BLIND RESULT image"),
        imageSaveInitialDirectory().getChildFile (name), "*.png", true);
    juce::Component::SafePointer<Component> safeThis (this);
    const auto opening = imageOpening;
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             #if ! JUCE_WINDOWS
                              | juce::FileBrowserComponent::warnAboutOverwriting
                             #endif
                              ,
                          [safeThis, opening, save = imageSave()] (const juce::FileChooser& chosen)
    {
        if (safeThis == nullptr) return;
        const auto file = chosen.getResult();
        if (file != juce::File {} && ! safeThis->imageOpeningStands (opening)) { save (file); return; } // says it is not saved
       #if JUCE_WINDOWS
        capture::choosePngTarget (file, [safeThis] (const juce::File& target, std::function<void (bool)> reply)
        {
            if (safeThis == nullptr) return;
            safeThis->replaceDialog = dialog::replaceImage (*safeThis, target.getFileName());
            dialog::ask (*safeThis->replaceDialog, *safeThis, juce::ModalCallbackFunction::create ([deliver = std::move (reply)] (int result)
            { deliver (capture::replacePngApproved (result)); }));
        }, [save] (const juce::File& target) { save (target); });
       #else
        if (file != juce::File {}) save (file.withFileExtension (".png"));
       #endif
    });
}

bool Component::imageOpeningStands (std::uint32_t opening) const
{
    return sheet->isVisible() && opening == imageOpening
        && current.generation == imageGeneration && current.trial.epoch == imageEpoch
        && current.stage == Stage::active && current.trial.revealed && ! current.trial.invalidated
        && (! imageHeld || memory->holds (current.generation, current.trial.epoch))
        && (! onResultOwner || onResultOwner (current.generation, current.trial.epoch));
}

std::function<bool (const juce::File&)> Component::imageSave()
{
    return [safeThis = juce::Component::SafePointer<Component> (this), opening = imageOpening] (const juce::File& file)
    {
        if (safeThis == nullptr) return false;
        if (safeThis->imageOpeningStands (opening)) return safeThis->saveImageTo (file);
        safeThis->setActionNotice ("Image not saved");
        return false;
    };
}

juce::File Component::imageSaveInitialDirectory() const
{
    if (lastImageFolder.isDirectory()) return lastImageFolder;
    const auto stored = ui_preferences::read (preferences, "blind-image-folder");
    juce::MemoryOutputStream decoded;
    if (stored.isNotEmpty() && juce::Base64::convertFromBase64 (decoded, stored))
    {
        const auto path = decoded.toUTF8();
        if (juce::File::isAbsolutePath (path))
        {
            const juce::File folder (path);
            if (folder.isDirectory()) return folder;
        }
    }
    return juce::File::getSpecialLocation (juce::File::userPicturesDirectory);
}

bool Component::saveImageTo (const juce::File& file)
{
    // Made on the message thread from the frozen RESULT; the audio is never touched.
    const auto opening = imageOpening;
    const auto generation = current.generation;
    const auto epoch = current.trial.epoch;
    const auto stillOwned = [this, opening, generation, epoch]
    {
        return current.generation == generation && current.trial.epoch == epoch && imageOpeningStands (opening);
    };
    if (! stillOwned()) return false;
    const auto saved = capture::writePng (blind_image::renderShared (sheet->facts()), file, stillOwned);
    if (saved == capture::PngSave::retired)
    {
        setActionNotice ("Image not saved");
        return false;
    }
    if (saved != capture::PngSave::saved)
    {
        sheet->setReason (saved == capture::PngSave::notMade ? "The image could not be made; try again"
            : saved == capture::PngSave::folderLocked ? "This folder cannot be written; choose another"
            : saved == capture::PngSave::notReplaced ? "The file could not be replaced; choose another name"
            : "The file could not be written; check free space");
        return false;
    }
    lastImageFolder = file.getParentDirectory();
    const bool folderRemembered = ui_preferences::write (preferences, "blind-image-folder", juce::Base64::toBase64 (lastImageFolder.getFullPathName()));
    closeImageSheet();
    setActionNotice (blind_image::saveNotice (namesRemembered, folderRemembered));
    return true;
}

void Component::resized()
{
    ScreenComponent::resized();
    sheet->setBounds (getLocalBounds());
}
}
