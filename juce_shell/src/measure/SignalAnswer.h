#pragma once
#include "MeasureLayout.h"
#include <array>
#include <cmath>
#include <optional>
namespace hypha::measure_face::signal_answer
{
// What one measurement answered: the level that was sent, the level that came back,
// and the difference between them. LEVEL x FREQ answers with one tone's peak (dBFS),
// LEVEL with the loudness of a tone or pink noise (LUFS-M). Read from the receipt's own
// values; a plan without a current receipt, or any other family, has no such answer.
struct Answer
{
    double change {}, sent {}, hz {}, top {};
    juce::String distortion;
    double back {}, peak {};
    bool loudness {}, pink {};
    bool left {}; // a stereo track: the tone is read on the left, while LUFS-M hears both sides
    double returned() const noexcept { return loudness ? back : sent + change; }
    const char* unit() const noexcept { return loudness ? " LU" : " dB"; }
    const char* scale() const noexcept { return loudness ? "LUFS" : "dBFS"; }
};
inline std::optional<Answer> readLoudness (const SignalSnapshot& snapshot)
{
    const auto& tone = snapshot.selection.segments.front();
    const auto status = snapshot.status.trim();
    if (! snapshot.loudness || ! status.endsWith (" LU") || (tone.wave != Wave::sine && tone.wave != Wave::pink)) return {};
    const auto change = status.dropLastCharacters (3).replace (juce::String::fromUTF8 (u8"\u2212"), "-");
    if (! change.containsOnly ("+-.0123456789") || ! change.containsAnyOf ("0123456789")) return {};
    const auto [sent, back] = *snapshot.loudness;
    if (! std::isfinite (sent) || ! std::isfinite (back) || std::abs (back - sent - change.getDoubleValue()) > 0.0051) return {};
    Answer out { change.getDoubleValue(), sent, tone.hz, 0., {} };
    out.back = back; out.peak = tone.peakDbfs; out.loudness = true; out.pink = tone.wave == Wave::pink;
    return out;
}
inline std::optional<Answer> read (const SignalSnapshot& snapshot)
{
    const auto& s = snapshot.selection;
    if (! snapshot.standaloneReceipt || snapshot.takeRequested || snapshot.takeInterrupted || ! s.usable()
        || s.edited || s.segments.size() != 1) return {};
    if (s.family == "LEVEL") return readLoudness (snapshot);
    if (s.family != "LEVEL x FREQ" || s.segments.front().wave != Wave::sine) return {};
    const auto parts = juce::StringArray::fromTokens (snapshot.status, "/", "");
    if (parts.size() != 3 || ! parts[0].trim().endsWith (" dB") || parts[0].trim().startsWith ("CHANGED ")
        || ! parts[1].trim().startsWith ("THD ") || ! parts[2].trim().endsWith (" kHz")) return {};
    const auto change = parts[0].trim().dropLastCharacters (3).replace (juce::String::fromUTF8 (u8"\u2212"), "-");
    if (! change.containsOnly ("+-.0123456789") || ! change.containsAnyOf ("0123456789")) return {};
    const auto& tone = s.segments.front();
    Answer out { change.getDoubleValue(), tone.peakDbfs, tone.hz, parts[2].getDoubleValue(), parts[1].trim().substring (4) };
    out.left = s.measuredChannels == 2;
    return out;
}
}
