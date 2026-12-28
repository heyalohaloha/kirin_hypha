#pragma once
// The words of one AUTO card: a short answer first, then the reading behind it.
// Nothing is measured or rounded anew here; without the full evidence a card keeps
// the text it already had.
#include "MeasureLayout.h"
#include "../signal/ProductAutoDynamics.h"
#include "../signal/ProductStereoSeries.h"
#include <optional>
namespace hypha::measure_face::card_words
{
struct Words { juce::String value, line; };
inline juce::String say (const char* japanese, const char* english)
{
    return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (japanese) : juce::String (english);
}
inline juce::String withPlus (const juce::String& number)
{
    return number.isNotEmpty() && juce::CharacterFunctions::isDigit (number[0]) && number.getDoubleValue() > 0. ? "+" + number : number;
}
// `state` is the row's state without the -144 dBFS floor: that floor is a level, never a limit of the delay.
inline std::optional<Words> delay (const InventoryEntry& entry, const juce::String& state)
{
    if (entry.title != "DELAY") return {};
    if (state != "The delay differs by frequency." || ! entry.reading.contains (" ... ") || ! entry.reading.endsWith (" samples"))
        return Words { entry.reading, i18n::tr (state) };
    const auto low = entry.reading.upToFirstOccurrenceOf (" ... ", false, false);
    // The sign is said on both ends or on neither: "-1.17 to +0.35", "2.05 to 3.78".
    const auto last = entry.reading.fromFirstOccurrenceOf (" ... ", false, false);
    const auto high = low.getDoubleValue() < 0. ? withPlus (last) : last;
    return Words { low + say (u8"〜", " to ") + high.dropLastCharacters (8), say (u8"samples・帯域別", "samples, by band") };
}
inline std::optional<Words> dynamics (const InventoryEntry& entry)
{
    if (entry.title != "DYNAMICS" || entry.state != signal_product::dynamics_answer::sameState) return {};
    return Words { say (u8"音量で変わらない", "Same at all levels"), say (u8"8 段の差 ", "within ") + entry.reading };
}
// Nothing rose above what the measurement can see: the limit it was checked to.
inline std::optional<Words> distortion (const InventoryEntry& entry)
{
    if (entry.title != "DISTORTION" || ! entry.state.startsWith ("THD ") || ! entry.reading.startsWith ("<= ")) return {};
    const auto number = entry.reading.substring (3);
    return Words { i18n::current() == i18n::Language::japanese ? number + juce::String::fromUTF8 (u8" 以下") : juce::String::fromUTF8 (u8"\u2264 ") + number,
                   say (u8"THD・測定限界", "THD, measurement limit") };
}
// A relative reading says which way it went, like the figure beside it.
inline juce::String relative (const InventoryEntry& entry)
{
    const bool change = (entry.title == "LOUDNESS" && entry.reading.endsWith (" LU")) || (entry.title == "AMPLITUDE" && entry.reading.endsWith (" dB"));
    return change && ! entry.reading.contains (" ... ") ? withPlus (entry.reading) : entry.reading;
}
inline std::optional<Words> loudness (const InventoryEntry& entry, const ObservedPoint* measured)
{
    if (entry.title != "LOUDNESS" || entry.state.isNotEmpty() || measured == nullptr || measured->varying
        || measured->selection.recipeCode != 16 || entry.reading.contains (" ... ")) return {};
    return Words { relative (entry), say (u8"ピンクノイズで測定", "with pink noise") };
}
// The largest distance between the two directly measured gains. It needs all 31 shared
// frequencies of one accepted pair; a missing one is never read as 0.
inline std::optional<Words> stereo (const AutoSnapshot& a, const InventoryEntry& entry, const ObservedPoint* measured)
{
    namespace spectral = signal_product::spectral;
    if (entry.title != "STEREO" || measured == nullptr || measured->spectrum.size() < 31) return {};
    const ObservedPoint* other = nullptr;
    for (const auto& point : a.points)
        if (signal_product::matrix_read::adjacent (point, *measured))
        {
            if (other != nullptr) return {};
            other = &point;
        }
    if (other == nullptr || other->spectrum.size() < 31) return {};
    double largest = 0.;
    unsigned leaks = 0;
    for (std::size_t i = 0; i < 31; ++i)
    {
        const auto& x = other->spectrum[i]; const auto& y = measured->spectrum[i];
        if (! spectral::has (x, 3) || ! spectral::has (y, 3) || x[1] != y[1] || ! std::isfinite (x[1]) || x[1] <= 0.
            || ! std::isfinite (x[2]) || ! std::isfinite (y[2])) return {};
        largest = std::max (largest, std::abs (x[2] - y[2]));
        for (const auto* z : { &x, &y })
            if (spectral::has (*z, 15) && std::isfinite ((*z)[6])) ++leaks;
    }
    const auto leak = entry.reading.fromFirstOccurrenceOf (" XT ", false, false);
    // 英語と同じ形。「漏れ最大 −120.00 dB」「…以下」は 300% の札で切れ、「≤」は和文の字の顔で化ける。
    const auto minus = leak.replaceCharacter ('-', juce::juce_wchar (0x2212));
    return Words { say (u8"差 ", "Diff ") + display_number::fixedAscii (largest, 2) + " dB",
                   leaks == 0 ? say (u8"漏れは未測定", "No leakage value")
                   : leaks < 62 || leak.isEmpty() ? say (u8"漏れは一部だけ測定", "Leakage: partial")
                                                  : say (u8"漏れ ", "Leakage ") + minus };
}
}
