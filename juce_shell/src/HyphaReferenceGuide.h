#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaPresentationContext.h"
#include "HyphaReferenceAppPickerGuide.h"

// The REFERENCE page's guide (INV-S41). B, C and V can be heard only while the DAW plays and once
// Kirin OS has delivered them; until then the page used to show greyed buttons and empty values
// with no reason. When neither can be heard, the guide takes the comparison's place and says the
// one next step, what A, B, C and V are, and where each of them stands. A source that cannot be heard
// yet explains itself on hover and on a click instead of doing nothing.
// A stopped V keeps its recovery action visible on its own page.
namespace hypha::reference_ui
{
struct State;

// What a role (B, C or V) still needs before it can be heard: its stage. Every stage's kind, status
// line, guide texts and wait limit come from one table (HyphaReferenceStages.h).
enum class SourceStep
{
    ready,
    waitingForKirinOs,
    registerVersion,
    chooseVersion,
    enableCheck,
    chooseSource,
    playDaw,
    aligning,
    noMatchingPassage,
    playAnotherPassage,
    verifyingSource,
    loadingAudio,
    outsideCue,
    outsideVersion,         // the playhead is where this Version has no audio
    preparing,
    openKirinOs,            // Kirin OS is closed
    rankSet,                // B: no B set is ranked for Hypha in Kirin OS
    setsNotRead,            // B: Kirin OS's B sets could not be read as a whole (an older or newer format)
    sourceChanged,
    sourceFormatChanged,
    sourceUnopenable,       // the source could not be opened or decoded
    sourceReadBlocked,      // macOS does not let the DAW read the file (ReferenceReadPermission.h)
    sourceUnavailable,      // Kirin OS cannot make the source available
    retryingSource,         // the local source monitor retries without ending the selection
    cacheSpaceUnavailable,  // temporary storage cannot accommodate the verified audio copy
    cacheWriteFailed,
    savedChoiceUnavailable, // the saved choice is no longer in Kirin OS
    channelsDiffer,         // the source is stereo and the track mono (a mono source plays on both)
    sourceRecordMismatch,   // Kirin OS's record of the source does not match its file
    sourceRecordUnsupported, // Kirin OS's record of the source is in a form this Hypha does not read
    publicationInvalid,     // Kirin OS's Reference publication (Preset, Work, catalog) was not read
    pastSongEnd,            // FOLLOW A: A's position (with the offset) is past the end of the song
    beforeSongStart,        // FOLLOW A: A's position (with the offset) is before the start of the song
    reattachChooseSource,   // matching media requires an explicit choice before V may resume
    levelCalibrationUnavailable, // V found a location but could not calibrate it
    sourceLevelUnavailable, // V cannot use an unmeasured source
    openHyphaReference,     // selected source metadata is ready; audio reads wait for this view
    sourceDecodeFailed,
    sourceRateDiffers,
    sourceEmpty,
    sourceLengthUnsupported,
    attention,              // a reason Hypha has no message for: said with its code, never guessed
};

struct Guide
{
    bool shown = false;
    juce::String heading, detail;
    SourceStep reference = SourceStep::ready, version = SourceStep::ready, check = SourceStep::ready;
    bool playing = false, stoppedVersion = false;
    bool suppressPreparationRows = false;
    int missingSlot = 0;          // Kirin OS がファイルを確かめられない役（2＝C）。その段は「準備中」と言わない
    bool analysisFailed = false;
};

// The source steps as the page states them, including B's existing editor step.
Guide guide (const State&);
juce::String stepText (SourceStep);
// "V: Choose a Version": the reason shown on hover and after a click on a V or C not ready yet.
juce::String unavailableText (const State&, bool version);

// What paintGuide showed whole: the heading, the reason, and the rows it drew (up to A, B, C, V).
// Text that does not fit is cut with an ellipsis, never compressed.
struct GuideFit
{
    bool heading = true, detail = true, rows = true;
    int rowCount = 0;
    bool footnote = false;
};
GuideFit paintGuide (juce::Graphics&, juce::Rectangle<int>, const Guide&, presentation::Context);
}
