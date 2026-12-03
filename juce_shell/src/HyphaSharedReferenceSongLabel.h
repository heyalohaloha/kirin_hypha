#pragma once
#include <juce_core/juce_core.h>

namespace hypha::reference_ui
{
// A shared label is display only. Keep the existing bounded wire field and report truncation.
inline juce::String sharedReferenceSongLabel (juce::String song, int bytes)
{
    song = song.replaceCharacters ("\r\n", "  ");
    if (song.getNumBytesAsUTF8() <= bytes) return song;
    const auto mark = juce::String::fromUTF8 (u8"…");
    if (bytes < mark.getNumBytesAsUTF8()) return {};
    while (song.isNotEmpty() && song.getNumBytesAsUTF8() + mark.getNumBytesAsUTF8() > bytes)
        song = song.dropLastCharacters (1);
    return song + mark;
}
}
