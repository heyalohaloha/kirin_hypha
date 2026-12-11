#pragma once
#include <juce_core/juce_core.h>

namespace hypha::reference_ui
{
// A shared label is display only. Keep the existing bounded wire field and report truncation.
inline juce::String sharedReferenceSongLabel (juce::String song, int bytes)
{
    if (bytes <= 0) return {};
    if (song.getNumBytesAsUTF8() <= bytes) return song.replaceCharacters ("\r\n", "  ");
    const auto mark = juce::String::fromUTF8 (u8"…");
    const auto room = bytes - static_cast<int> (mark.getNumBytesAsUTF8());
    if (room < 0) return {};
    // Scan the wire-size prefix once; do not repeatedly copy and remeasure
    // the full project title while a meter update is being published.
    auto cursor = song.getCharPointer();
    int used = 0, count = 0;
    while (! cursor.isEmpty())
    {
        const auto ch = cursor.getAndAdvance();
        const int width = ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4;
        if (width > room - used) break;
        used += width;
        ++count;
    }
    return song.substring (0, count).replaceCharacters ("\r\n", "  ") + mark;
}
}
