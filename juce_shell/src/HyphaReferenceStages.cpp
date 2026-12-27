#include "HyphaReferenceStages.h"

#include "HyphaReferenceComponent.h"
#include "HyphaReferencePreparationWatch.h"

#include <array>

namespace hypha::reference_ui
{
namespace
{
using K = StatusKind;
using W = WaitBudget;

// SourceStep の順。足した段階は表にも足す（数が合わなければ build で止まる）。
const std::array<Stage, stageCount> stages { {
    // ready
    { K::ready, W::none, "READY / A REMAINS LIVE", "", "Ready", "", "" },
    // waitingForKirinOs
    { K::waiting, W::kirinOsResponse, "WAITING FOR KIRIN OS REFERENCE / KEEP KIRIN OS OPEN",
      "CHECKING", "Waiting for Kirin OS", "Receiving from Kirin OS",
      "Versions and References registered in Kirin OS arrive here automatically." },
    // registerVersion
    { K::unable, W::none, "NO VERSION FOR V / REGISTER A VERSION IN KIRIN OS", "", "Register a Version in Kirin OS",
      "Register a Version of this song in Kirin OS",
      "V plays another Version of the song you are playing, registered in Kirin OS." },
    // chooseVersion
    { K::unable, W::none, "NO VERSION CHOSEN / PLAY A OR CHOOSE VERSION V", "", "Play A or choose a Version", "Play A or choose a Version for V",
      "AUTO finds it while A plays, or choose it in V / VERSION above. V plays another Version of the song you are playing." },
    // enableCheck
    { K::unable, W::none, "NO CHECK SET FOR C / ADD SONGS TO A CHECK SET IN KIRIN OS", "", "Add songs to a CHECK SET in Kirin OS",
      "No CHECK SET for C in Kirin OS", "Add songs to a CHECK SET in Kirin OS to compare with A." },
    // chooseSource
    { K::unable, W::none, "NO SOURCE FOR %1 / CHOOSE A SOURCE IN KIRIN OS", "", "Choose a source in Kirin OS",
      "Choose a source for %1 in Kirin OS", "Choose a source in Kirin OS to compare its section with A." },
    // playDaw
    { K::waiting, W::none, "%1 WAITS FOR THE DAW / PLAY A TO AUDITION", "", "Play the song to compare",
      "Play the song in your DAW", "B: Reference song / C: Check source / V: another Version of this song" },
    // aligning（30 秒再生しても合わないときは、黙って待たせず何が起きているかと直し方を言う。段は待機のまま：
    // 合えば選び直し無しで鳴る）
    { K::waiting, W::alignmentPlay, "ALIGNING VERSION V / KEEP PLAYING", "NO MATCH IN 30 s OF PLAY / CHOOSE THE VERSION AGAIN",
      "Aligning with A. Keep playing", "Aligning V with A", "Keep playing. V must be a Version of the song you are playing." },
    // noMatchingPassage
    { K::unable, W::none, "NO VERIFIED MATCH / CHECK VERSION V", "", "No verified match here; check Version",
      "V did not match this passage", "Check that V is a Version of A at this POST, or play a different matching passage." },
    // playAnotherPassage
    { K::waiting, W::none, "THIS PASSAGE REPEATS IN V / PLAY ANOTHER PASSAGE TO ALIGN V", "", "Play another passage",
      "Play another passage to align V", "This passage repeats in V. Play a part that occurs only once." },
    // verifyingSource
    { K::waiting, W::preparation, "VERIFYING SOURCE / WAIT A MOMENT", "CHECKING",
      "Verifying source", "Verifying %1 source", "The source is being checked. A stays live." },
    // loadingAudio
    { K::waiting, W::pages, "LOADING %1 AT PLAYHEAD / KEEP PLAYING", "CHECKING",
      "Loading audio here; keep playing", "Loading %1 at the playhead", "Keep playing while audio loads." },
    // outsideCue
    { K::unable, W::none, "OUTSIDE %1 CUE / MOVE OR CHOOSE LONGER CUE", "", "Outside Cue; move or choose longer Cue",
      "This playhead is outside %1's Cue",
      "Move to the comparison passage, or choose a longer or looping Cue in Kirin OS. A stays live." },
    // outsideVersion
    { K::unable, W::none, "OUTSIDE %1 / MOVE THE PLAYHEAD", "", "Outside this Version; move the playhead",
      "This playhead is outside %1",
      "Move the playhead to where this Version has audio. A stays live." },
    // preparing
    { K::waiting, W::preparation, "PREPARING %1 / WAIT A MOMENT", "CHECKING",
      "Preparing", "Preparing %1", "This takes a moment." },
    // openKirinOs
    { K::unable, W::none, "KIRIN OS IS CLOSED / OPEN KIRIN OS", "", "Open Kirin OS", "Open Kirin OS",
      "Versions and References registered in Kirin OS arrive here automatically." },
    // rankSet
    { K::unable, W::none, "NO REFERENCE SET FOR HYPHA / RANK A REFERENCE SET FOR HYPHA IN KIRIN OS", "", "Rank a Reference set for Hypha in Kirin OS",
      "Rank a Reference set for Hypha in Kirin OS", "B plays the Reference songs you rank for Hypha in Kirin OS." },
    // setsNotRead
    { K::unable, W::none, "REFERENCE SETS NOT READ / UPDATE KIRIN OS AND HYPHA", "", "Update Kirin OS and Hypha",
      "Kirin OS's Reference sets were not read", "Update Kirin OS and Hypha to the same release." },
    // sourceChanged
    { K::unable, W::none, "SOURCE CHANGED / PREPARE AGAIN IN KIRIN OS", "", "Prepare the source again in Kirin OS",
      "The source of %1 changed", "Prepare it again in Kirin OS. A stays live." },
    // sourceFormatChanged
    { K::unable, W::none, "SOURCE FORMAT CHANGED / VERIFY IN KIRIN OS", "", "Verify the source in Kirin OS",
      "The format of %1's source changed", "Verify it in Kirin OS. A stays live." },
    // sourceUnopenable
    { K::unable, W::none, "SOURCE COULD NOT BE OPENED / CHECK THE SOURCE IN KIRIN OS", "", "Check the source in Kirin OS",
      "%1's source could not be opened", "Check the source file in Kirin OS. A stays live." },
    // sourceReadBlocked：macOS が DAW にファイルの読み込みを許していない。待っても直らず、直すのはシステム設定だけ。
    { K::unable, W::none, "MACOS BLOCKS THE FILE / ALLOW THE DAW IN SYSTEM SETTINGS", "", "Allow the DAW in System Settings",
      "macOS blocks %1's audio file",
      "System Settings > Privacy & Security > Files & Folders: allow your DAW. A stays live." },
    // sourceUnavailable
    { K::unable, W::none, "SOURCE UNAVAILABLE / CHECK THE SOURCE IN KIRIN OS", "", "Check the source in Kirin OS", "%1's source is unavailable",
      "Check the source file in Kirin OS. A stays live." },
    // retryingSource
    { K::waiting, W::pages, "SOURCE UNAVAILABLE / RETRYING", "SOURCE UNAVAILABLE / RETRYING", "Verifying source",
      "Verifying %1 source", "The source is being checked. A stays live." },
    // cacheSpaceUnavailable / cacheWriteFailed
    { K::waiting, W::pages, "NOT ENOUGH DISK SPACE / FREE DISK SPACE", "NOT ENOUGH DISK SPACE / FREE DISK SPACE", "Free disk space",
      "Not enough disk space", "Free space on the temporary storage volume. The selection retries automatically." },
    { K::waiting, W::pages, "REFERENCE COPY FAILED / CHECK TEMPORARY STORAGE", "REFERENCE COPY FAILED / CHECK TEMPORARY STORAGE", "Check temporary storage",
      "Reference copy failed", "Check that temporary storage is writable. The selection retries automatically." },
    // savedChoiceUnavailable
    { K::unable, W::none, "SAVED CHOICE UNAVAILABLE / CHOOSE AGAIN", "", "Choose again", "Saved choice for %1 unavailable",
      "Choose the source again. A stays live." },
    // channelsDiffer（2026-10-19：mono の音源は stereo の track でも左右に写して鳴らす。stereo の音源を mono の
    // track では混ぜずに断る）
    { K::unable, W::none, "STEREO SOURCE ON A MONO TRACK / USE A STEREO TRACK", "",
      "Stereo source on a mono track", "%1's source is stereo and this track is mono",
      "A stereo source plays on a stereo track. A mono source plays on either. A stays live." },
    // sourceRecordMismatch：Kirin OS の音源の記録がファイルと合わない（Kirin OS が書き直せば直る）
    { K::unable, W::none, "SOURCE RECORD DOES NOT MATCH / PREPARE AGAIN IN KIRIN OS", "", "Source record does not match",
      "%1's source record does not match its file", "Prepare it again in Kirin OS. A stays live." },
    // sourceRecordUnsupported：この Hypha が読めない形の記録
    { K::unable, W::none, "SOURCE RECORD NOT READ / UPDATE KIRIN OS AND HYPHA", "", "Source record not read",
      "%1's source record was not read", "Update Kirin OS and Hypha to the same release. A stays live." },
    // publicationInvalid：Kirin OS の Reference の公開（Preset・Work・catalog）を読めない。状態の行と同じ直し方
    { K::unable, W::none, "REFERENCE PUBLICATION INVALID / PUBLISH AGAIN IN KIRIN OS", "", "Publication not read",
      "%1's Reference publication was not read", "Publish it again in Kirin OS. A stays live." },
    // pastSongEnd・beforeSongStart：FOLLOW A で A の位置（＋ずらし）が曲の外。A が鳴る。曲の中へ戻れば押し直さずに戻る。
    { K::unable, W::none, "%1 PAST SONG END, A PLAYING / MOVE A BACK OR CHOOSE LOOP", "", "Past the song's end; move A back",
      "A is past the end of %1's song", "FOLLOW A plays the song at A's position. Move A back into the song, or choose LOOP." },
    { K::waiting, W::none, "%1 BEFORE SONG START, A PLAYING / KEEP PLAYING", "", "Before the song's start; keep playing",
      "A is before the start of %1's song", "The offset moves the song after A. It starts when A reaches it." },
    // reattachChooseSource: a retained V needs an explicit choice, not another publication.
    { K::unable, W::none, "A STAYS LIVE / CHOOSE THE SOURCE AGAIN", "", "Choose again", "Choose again",
      "A stays live. Choose the source again." },
    { K::unable, W::none, "LEVEL NOT MATCHED / Play another passage", "", "Play another passage",
      "LEVEL NOT MATCHED", "Play another passage" },
    { K::unable, W::none, "Source measurements are missing. / Prepare this source again in Kirin OS.", "", "Prepare the source again in Kirin OS",
      "Prepare the source again in Kirin OS", "Source measurements are missing. Prepare this source again in Kirin OS." },
    { K::unable, W::none, "SOURCE READ DEFERRED / OPEN REFERENCE IN HYPHA", "", "Open REFERENCE in Hypha",
      "Open REFERENCE in Hypha", "The selection is kept. Open this view to prepare the source." },
    // sourceDecodeFailed
    { K::unable, W::none, "AUDIO COULD NOT BE DECODED / CHECK THE AUDIO FILE IN KIRIN OS", "", "Check the audio file in Kirin OS",
      "Cannot decode %1's audio", "Choose readable audio in Kirin OS." },
    // sourceRateDiffers
    { K::unable, W::none, "SOURCE RATE DIFFERS / SELECT AUDIO AT THE DAW RATE", "", "Choose audio at the DAW rate",
      "Sample rate differs for %1", "Choose audio at the DAW sample rate." },
    // sourceEmpty
    { K::unable, W::none, "SOURCE HAS NO AUDIO / CHOOSE ANOTHER SOURCE", "", "Choose another audio file",
      "%1's file has no audio samples", "Choose a file with audio in Kirin OS." },
    // sourceLengthUnsupported
    { K::unable, W::none, "SOURCE LENGTH NOT SUPPORTED / CHOOSE A SHORTER FILE", "", "Choose a shorter audio file",
      "%1's file length is not supported", "Choose a shorter source file in Kirin OS." },
    // attention：Hypha に文の無い理由。直し方を推測せず、案内に理由のコードを残す（2026-10-18）
    { K::unable, W::none, "SOURCE NOT USABLE IN HYPHA / CHOOSE ANOTHER SOURCE", "", "Not usable in Hypha",
      "%1's source is not usable in Hypha", "A stays live. Choose another source." },
} };
}

const Stage& stageOf (SourceStep step) noexcept
{
    const auto index = static_cast<std::size_t> (step);
    return stages[index < stages.size() ? index : stages.size() - 1];
}

juce::String stageLine (SourceStep step, int slot)
{
    return juce::String (stageOf (step).status).replace ("%1", roleLetter (slot));
}

juce::String stageHeading (SourceStep step, int slot)
{
    return juce::String (stageOf (step).heading).replace ("%1", roleLetter (slot));
}

double budgetSeconds (WaitBudget budget) noexcept
{
    switch (budget)
    {
        case WaitBudget::kirinOsResponse: return PreparationBudget::kirinOsResponseSeconds;
        case WaitBudget::pages: return PreparationBudget::pageReadSeconds;
        case WaitBudget::preparation: return PreparationBudget::preparationSeconds;
        case WaitBudget::alignmentPlay: return PreparationBudget::alignmentPlaySeconds;
        case WaitBudget::none: break;
    }
    return 0.0;
}

juce::String cueSubstituteLine (CueSubstitute substitute)
{
    switch (substitute)
    {
        case CueSubstitute::wholeSong: return "C COMPARED OVER THE WHOLE SONG / MEASURE ITS CUE IN KIRIN OS";
        case CueSubstitute::cueRateMismatch: return "Cue and analysis sample rates differ. Select the matching Version and remeasure the Cue in Kirin OS.";
        case CueSubstitute::noSpectrum: return "C SPECTRUM WAITS FOR ITS CUE VALUES / MEASURE ITS CUE IN KIRIN OS";
        case CueSubstitute::lengthDiffers: return "C SPECTRUM NOT SHOWN / THE FILE'S REAL LENGTH DIFFERS / VERIFY IN KIRIN OS";
        case CueSubstitute::none: break;
    }
    return {};
}

juce::String stepText (SourceStep step)
{
    return stageOf (step).brief;
}

StatusKind kindOf (SourceStep step) noexcept
{
    return stageOf (step).kind;
}
}
