#pragma once

#include "MeasureLayout.h"
#include "../HyphaLanguage.h"

// The product's step words ("PRESS 3 · -20 dBFS", "POST MUTE 1 · -60 dBFS") are
// records and conditions, not instructions: the screen says what to do, naming the button as it
// reads. Only what is drawn changes; the stored status keeps the product's word.
namespace hypha::measure_face
{
struct StepWords
{
    bool press = false, muted = false, checking = false;
    int step = 0;
    juce::String level, note; // note: a witness word such as " / LEAK"
};
inline StepWords stepWords (const juce::String& status)
{
    StepWords out;
    out.press = status == "PRESS" || status.startsWith ("PRESS ");
    out.muted = status == "POST MUTE" || status.startsWith ("POST MUTE ");
    out.checking = status == "CHECKING" || status.startsWith ("CHECKING ");
    if (! out.press && ! out.muted && ! out.checking) return out;
    auto head = status.substring (out.press ? 5 : out.muted ? 9 : 8);
    if (const auto at = head.indexOf (juce::String::fromUTF8 (u8" · ")); at >= 0)
    {
        out.level = head.substring (at + 3);
        head = head.substring (0, at);
    }
    const auto last = head.fromLastOccurrenceOf (" ", false, false);
    if (last.isNotEmpty() && last.containsOnly ("0123456789"))
    {
        out.step = last.getIntValue();
        head = head.upToLastOccurrenceOf (" ", false, false);
    }
    out.note = head;
    return out;
}
// The first press sends only the two quiet pilots (-60 and -40 dBFS). The offer after them is
// the one question: the user has looked at the master meter.
inline bool asksAfterQuiet (const StepWords& words) noexcept { return words.press && words.step == 3; }
inline bool quietPilot (const StepWords& words) noexcept
{ return (words.muted || words.checking) && words.step >= 1 && words.step <= 2; }
// Empty when the status is not a step word.
inline juce::String stepSentence (const juce::String& status)
{
    const auto words = stepWords (status);
    const bool japanese = i18n::current() == i18n::Language::japanese;
    const auto say = [japanese] (const char* en, const char* ja)
    { return juce::String::fromUTF8 (japanese ? ja : en); };
    juce::String sentence;
    if (words.press)
        sentence = MeasureLayout::confirmationHelp (true, japanese, asksAfterQuiet (words));
    else if (quietPilot (words))
        sentence = say ("Checking with quiet sounds. Watch the master meter.",
                        u8"小さな音で確認中です。マスターのメーターを見ます。");
    else if (words.muted)
        sentence = say ("Measuring. POST is muted.", u8"測定中です。POSTの出力は無音です。");
    else return {};
    return sentence + words.note;
}
}
