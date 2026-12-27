#pragma once

// 300% の B・C・V の画面で項目を指したときに下の行に出す説明（HyphaReferenceHelp.h）。何を測っていて何に使うかを
// 一行で言う（良し悪しは書かない。R-22）。日本語は HyphaJapaneseReferenceAbcv.cpp。どれも 300% の足元の行に
// 両言語で収まる（ReferenceHoverHelpTest.h）。
namespace hypha::reference_ui::help_text
{
// 範囲の帯（HyphaReferenceRangeStrips.cpp）。
inline constexpr const char* strips = "Bars: each window without its lowest and highest 10%, the mark is the median. A gold, the compared side cyan.";
inline constexpr const char* crest = "Crest: how far peaks rise above the average (sample peak over RMS), moment by moment.";
inline constexpr const char* movement = "Loudness movement: variation in loudness over 3-second windows around the median.";
inline constexpr const char* momentary = "Distribution of loudness in 400 ms windows, with the compared side at its playback level.";
inline constexpr const char* width = "Width: side against mid, up to 150%. Shows how wide the stereo image is.";
inline constexpr const char* correlation = "Correlation: how alike left and right move. +1 the same, 0 unrelated, -1 opposite.";
inline constexpr const char* peak = "Peak of each moment (dBFS), with the compared side at the level it plays at.";
inline constexpr const char* rms = "RMS of each moment (dBFS), the body of the sound, with the compared side at its playing level.";
inline constexpr const char* onset = "Onset: how sharply the level rises from the moment before. Shows the attacks.";
inline constexpr const char* attack = "Attack: how far each moment's peak stands above its loudness (LUFS-M); limiting lowers it.";
inline constexpr const char* timeLines = "The first fact over the last 30 seconds: A gold, V cyan, scaled to the lines.";

// スペクトルと 4 帯域（HyphaReferenceCueSummary.cpp・HyphaReferenceVersionPage.cpp・HyphaReferenceBalance.cpp）。
inline constexpr const char* cueSpectrum = "Spectrum of C's Cue with its target range, and A over the chosen window, with C at its playing level.";
inline constexpr const char* versionSpectrum = "Spectrum of A and V over the same aligned section, with V at the level it plays at.";
inline constexpr const char* balance = "Balance: A over the chosen window, the chosen song or target, and the set's range, at B's level.";
inline constexpr const char* blauert = "Blauert's bands: A's 1 kHz against 300-400 Hz and 3-4 kHz, bands tied to sensed distance.";
inline constexpr const char* cueBands = "Four bands: how much more or less A has than C in each band, after matching level.";
inline constexpr const char* versionBands = "Four bands: how much more or less A has than V in each band, over the same section.";

// C の画面のほかの項目（HyphaReferenceComponent.cpp・HyphaReferenceCheckPage.cpp）。
inline constexpr const char* integrated = "Integrated loudness of A's recent window and of C, and how A compares with C.";
inline constexpr const char* truePeak = "Highest true peak of A and of C at the level C plays at, and how A compares.";
inline constexpr const char* cueBar = "Where C's Cue sits in the song and its loop. The line is C's playing position.";
inline constexpr const char* cueBarFollow = "FOLLOW A: C plays the whole song from A's position. The line is C's playing position.";
inline constexpr const char* match = "The gain C plays at: matched to A's recent window, or the gain it plays at now.";
inline constexpr const char* checkTabs = "Checks of this CHECK SET from Kirin OS. Choosing one keeps the song.";
// C は何のためか（2026-11-11：初めての人に C の役目が伝わっていなかった）。C のボタン・CHECK SET の欄と見出し・C の案内。
// C の曲は CHECK セットの曲。CHECK セットに曲が無い時は、Kirin OS が 1 位の Reference のセットの曲を渡す。
// C の比べる値 CUE／SONG（HyphaReferenceSongSwitch.h）と、SONG の図・4 帯域（HyphaReferenceCueSummary.cpp）。
inline constexpr const char* songCompare = "CUE compares C's Cue with A's recent window. SONG compares C's whole song with A from the DAW's start.";
inline constexpr const char* songSpectrum = "Spectrum of C's whole song with its range, and A from the DAW's start, at the same loudness.";
inline constexpr const char* songBands = "Four bands: how much more or less A from the start has than C's whole song, at the same loudness.";
inline constexpr const char* cueBarSong = "SONG compares the whole song, framed in gold. The inner box is the Cue C plays.";
inline constexpr const char* checkPurpose = "C compares A with a section of a CHECK SET song, or of a first Reference set song if it has none.";

// V と B の画面の部品（HyphaReferenceHoverHelp.cpp）。
inline constexpr const char* versionTabs = "WHOLE shows the song; other views compare A and V over the same section.";
inline constexpr const char* versionMixContext = "V works best with Hypha on the 2Mix.";
inline constexpr const char* whole = "The whole song: A above V, peak outside and RMS inside. Select a region to compare.";
inline constexpr const char* songs = "Reference songs: the LUFS-I of each Cue and the gain MATCH would play it at.";
// B・C の流し方とずらし（HyphaReferenceRoles.cpp。B と C で 1 つの選択）。
inline constexpr const char* loop = "LOOP: B and C repeat their Cue, the section chosen in Kirin OS.";
inline constexpr const char* followA = "FOLLOW A: B and C play the whole song from A's position in the DAW.";
inline constexpr const char* earlier = "Move the song 0.1 s back against A (Shift: 0.01 s).";
inline constexpr const char* offset = "How far the song plays ahead of A. Click for 0. Changing the song or B/C also sets 0.";
inline constexpr const char* later = "Move the song 0.1 s ahead of A (Shift: 0.01 s).";

// B の Balance の重ね比べ（HyphaReferenceOverlay.h）：ALL の図、ONE／ALL の切り替え、一覧の番号。
inline constexpr const char* balanceAll = "Balance: A over the chosen window and the lines you show, each at the level B plays it at.";
inline constexpr const char* overlay = "ONE: A, the chosen song or target and the set's range. ALL: A with your chosen lines.";
inline constexpr const char* overlayNumber = "Show or hide this line in Balance. B's song does not change.";
inline constexpr const char* drawing = "LINES: each line you turn on. SHAPE: their mean and range. ALL SHAPE: of every song and target.";
inline constexpr const char* balanceShape = "Balance: A over the chosen window, with the mean and range of the songs and targets in it.";

// 説明の全部（足したらここにも足す。試験は全部を両言語で確かめる：足元の行に収まる・日本語に英語が残らない）。
inline constexpr const char* all[] { strips, crest, movement, momentary, width, correlation, peak, rms, onset, attack,
                                     timeLines, cueSpectrum, versionSpectrum, balance, blauert, cueBands, versionBands,
                                     integrated, truePeak, cueBar, match, checkTabs, checkPurpose, versionTabs, versionMixContext, whole, songs,
                                     balanceAll, overlay, overlayNumber, drawing, balanceShape,
                                     loop, followA, earlier, offset, later, cueBarFollow, songCompare, songSpectrum, songBands, cueBarSong };
}
