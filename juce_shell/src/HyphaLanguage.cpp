#include "HyphaLanguage.h"

#include "HyphaJapaneseCatalog.h"

#include <array>
#include <atomic>
#include <unordered_map>

namespace hypha::i18n
{
namespace
{
std::atomic<int> currentLanguage { static_cast<int> (Language::english) };
std::atomic<unsigned int> languageRevision { 0u };
std::atomic<bool> languageIsHeld { false };
std::atomic<MissObserver> missObserver { nullptr };

// An entry whose English carries %1 to %3. `literals` holds the fixed text around the values, one
// more than `slots`, which numbers the values in the order they appear in the English.
struct Pattern
{
    std::vector<juce::String> literals;
    std::vector<int> slots;
    juce::String japanese;
};

struct Catalog
{
    std::unordered_map<juce::String, juce::String> exact;
    std::vector<Pattern> patterns;
};

bool compilePattern (const juce::String& english, const juce::String& japanese, Pattern& pattern)
{
    juce::String literal;
    for (int index = 0; index < english.length(); ++index)
    {
        const auto character = english[index];
        const auto next = index + 1 < english.length() ? english[index + 1] : 0;
        if (character == '%' && next >= '1' && next <= '3')
        {
            pattern.literals.push_back (literal);
            pattern.slots.push_back (static_cast<int> (next - '0'));
            literal.clear();
            ++index;
            continue;
        }
        literal += juce::String::charToString (character);
    }
    pattern.literals.push_back (literal);
    pattern.japanese = japanese;
    return ! pattern.slots.empty();
}

const Catalog& japaneseCatalog()
{
    static const Catalog lookup = []
    {
        Catalog built;
        for (const auto& section : catalog::sections())
            for (std::size_t index = 0; index < section.count; ++index)
            {
                const auto english = juce::String::fromUTF8 (section.entries[index].english);
                auto japanese = juce::String::fromUTF8 (section.entries[index].japanese)
                    .replace ("(", juce::String::fromUTF8 (u8"（")).replace (")", juce::String::fromUTF8 (u8"）"));
                // Catalog prose only: names inserted into patterns keep their literal spelling.
                if (! japanese.startsWith (juce::String::fromUTF8 (u8"MID："))
                    && ! japanese.startsWith (juce::String::fromUTF8 (u8"SIDE：")))
                    japanese = japanese.replace (" / ", juce::String::fromUTF8 (u8" ／ "));
                Pattern pattern;
                if (compilePattern (english, japanese, pattern))
                    built.patterns.push_back (std::move (pattern));
                else
                    built.exact.emplace (english, japanese);
            }
        return built;
    }();
    return lookup;
}

bool isFactSeparator (juce::juce_wchar character) noexcept
{
    return character == '/' || character == 0x00b7;
}

// " / " and "  ·  " join separate facts (translateParts).
bool joinsFacts (const juce::String& text) noexcept
{
    for (int index = 1; index + 1 < text.length(); ++index)
        if (isFactSeparator (text[index]) && text[index - 1] == ' ' && text[index + 1] == ' ')
            return true;
    return false;
}

// Values are found left to right: each one runs up to the next fixed text, the last one up to the
// fixed text that ends the English. A value is never empty.
bool matchPattern (const Pattern& pattern, const juce::String& text,
                   std::array<juce::String, 4>& values)
{
    const auto& first = pattern.literals.front();
    const auto& last = pattern.literals.back();
    if (! text.startsWith (first) || ! text.endsWith (last)
        || text.length() < first.length() + last.length() + 1)
        return false;
    const auto valuesEnd = text.length() - last.length();
    auto position = first.length();
    for (std::size_t index = 0; index < pattern.slots.size(); ++index)
    {
        const auto finalValue = index + 1 == pattern.slots.size();
        const auto& following = pattern.literals[index + 1];
        const auto valueEnd = finalValue ? valuesEnd : text.indexOf (position + 1, following);
        if (valueEnd <= position || valueEnd > valuesEnd)
            return false;
        // A value is one piece of one line; several lines are translated one by one.
        const auto value = text.substring (position, valueEnd);
        if (value.containsChar ('\n'))
            return false;
        values[static_cast<std::size_t> (pattern.slots[index])] = value;
        position = finalValue ? valueEnd : valueEnd + following.length();
    }
    return position == valuesEnd;
}

// A value inside a pattern can itself be catalog prose, a state inside a sentence ("B: %1" around
// "KIRIN OS PREPARES 2 SONGS FIRST"): it is translated whole, by a pattern of its own, or part by
// part, down to this many sentences deep. Below that only a whole entry is looked up.
constexpr int nestingLimit = 3;

juce::String translateParts (const Catalog&, const juce::String&, int depth);

juce::String exactOrPattern (const Catalog&, const juce::String&, bool& found, int depth = 0);

// A text made of several catalog sentences ("PRE. " + what a value is + the Session note) reads
// sentence by sentence: from the start, the longest run up to a sentence end (". ") the catalog
// has, then the next. Empty unless every sentence is found, so a text is never half translated.
juce::String translateSentences (const Catalog& catalog, const juce::String& text, int depth)
{
    std::vector<int> ends;
    for (int index = 1; index + 1 < text.length(); ++index)
        if (text[index] == '.' && text[index + 1] == ' ')
            ends.push_back (index + 1);
    if (ends.empty())
        return {};
    ends.push_back (text.length());
    juce::String result;
    for (int start = 0; start < text.length();)
    {
        auto next = start;
        for (auto end = ends.rbegin(); end != ends.rend() && *end > start && next == start; ++end)
        {
            bool found = false;
            const auto sentence = exactOrPattern (catalog, text.substring (start, *end), found, depth);
            if (! found)
                continue;
            result += sentence;
            next = *end + 1;  // past the space that ends the sentence
        }
        if (next == start)
            return {};
        start = next;
    }
    return result;
}

juce::String nestedValue (const Catalog& catalog, const juce::String& value, int depth)
{
    if (depth >= nestingLimit)
    {
        const auto nested = catalog.exact.find (value);
        return nested != catalog.exact.end() ? nested->second : value;
    }
    bool found = false;
    const auto whole = exactOrPattern (catalog, value, found, depth + 1);
    if (found)
        return whole;
    const auto sentences = translateSentences (catalog, value, depth + 1);
    return sentences.isNotEmpty() ? sentences : translateParts (catalog, value, depth + 1);
}

juce::String exactOrPattern (const Catalog& catalog, const juce::String& text, bool& found, int depth)
{
    found = true;
    if (const auto entry = catalog.exact.find (text); entry != catalog.exact.end())
        return entry->second;
    for (const auto& pattern : catalog.patterns)
    {
        std::array<juce::String, 4> values;
        if (! matchPattern (pattern, text, values))
            continue;
        auto result = pattern.japanese;
        bool spansFacts = false;
        for (const auto slot : pattern.slots)
        {
            const auto& value = values[static_cast<std::size_t> (slot)];
            // A value holds one fact, or several facts the catalog has as one sentence ("V: %1" around a
            // "reason / fix"). "OUTSIDE %1 CUE" must not take "B CUE / MOVE OR CHOOSE LONGER" as its value:
            // such a text is translated fact by fact instead.
            if (joinsFacts (value))
            {
                const auto sentence = catalog.exact.find (value);
                spansFacts = sentence == catalog.exact.end();
                if (spansFacts) break;
                result = result.replace ("%" + juce::String (slot), sentence->second);
                continue;
            }
            result = result.replace ("%" + juce::String (slot), nestedValue (catalog, value, depth));
        }
        if (spansFacts)
            continue;
        return result;
    }
    found = false;
    return text;
}

// "PART / PART" statuses and "PART  ·  PART" Guide facts join separate facts; each part is looked
// up on its own when the whole is not in the catalog. The spaces around each separator are kept.
juce::String translateParts (const Catalog& catalog, const juce::String& text, int depth)
{
    juce::StringArray parts, separators;  // separators[i] sits between parts[i] and parts[i + 1]
    auto start = 0;
    for (auto slash = 0; slash < text.length(); ++slash)
    {
        if (! isFactSeparator (text[slash]) || slash == 0 || slash + 1 >= text.length()
            || text[slash - 1] != ' ' || text[slash + 1] != ' ')
            continue;
        if (slash - 1 < start)
            continue;
        auto partEnd = slash - 1;
        while (partEnd > start && text[partEnd - 1] == ' ')
            --partEnd;
        auto nextStart = slash + 2;
        while (nextStart < text.length() && text[nextStart] == ' ')
            ++nextStart;
        parts.add (text.substring (start, partEnd));
        separators.add (text.substring (partEnd, nextStart));
        start = nextStart;
    }
    if (start == 0)
        return text;
    parts.add (text.substring (start));
    juce::String result;
    auto translatedAny = false;
    for (auto i = 0; i < parts.size(); ++i)
    {
        bool found = false;
        auto translated = juce::String();
        // A status the catalog has as one exact "PART / PART" sentence keeps its single-spaced " / " inside a longer
        // line whose facts are joined by "  /  " (the B page adds a publication notice to the audition line). Only
        // exact entries: a pattern such as "A %1 / %2 s" would take two separate facts ("A LAST 18 s / C LOUDEST 30 s").
        if (i + 1 < parts.size() && separators[i] == " / ")
            if (const auto joined = catalog.exact.find (parts[i] + " / " + parts[i + 1]); joined != catalog.exact.end())
            {
                translated = joined->second;
                found = true;
                ++i;
            }
        if (! found)
            translated = exactOrPattern (catalog, parts[i], found, depth);
        result += translated;
        translatedAny = translatedAny || found;
        if (i < separators.size())
            result += separators[i].replace ("/", juce::String::fromUTF8 (u8"／"));
    }
    return translatedAny ? result : text;
}

// A name Kirin OS ranked for Hypha ("Mastering · tone, level, and dynamics   1 / 3", HyphaReferenceRuntimeView.h and
// PluginEditorReferenceRoles.cpp) reads the name in the catalog and keeps the rank. Empty when the text is not one.
juce::String translateRanked (const Catalog& catalog, const juce::String& text)
{
    const auto split = text.lastIndexOf ("   ");
    if (split <= 0) return {};
    const auto rank = text.substring (split + 3);
    const auto slash = rank.indexOf (" / ");
    const auto place = rank.substring (0, juce::jmax (0, slash)), count = rank.substring (slash + 3);
    if (slash <= 0 || count.isEmpty() || ! place.containsOnly ("0123456789") || ! count.containsOnly ("0123456789"))
        return {};
    bool found = false;
    const auto name = exactOrPattern (catalog, text.substring (0, split), found);
    return found ? name + text.substring (split) : juce::String {};
}

// A name with one of Hypha's state words after it ("reference 2   NOT FOUND", the B song box and the
// CHECK SET box): the word reads in the catalog and the name stays exactly as written (a song or set
// name is never translated, even one that ends in an upper-case word). Empty otherwise.
juce::String translateStateWord (const Catalog& catalog, const juce::String& text)
{
    const auto split = text.lastIndexOf ("   ");
    if (split <= 0) return {};
    const auto word = text.substring (split + 3);
    if (word != "NOT FOUND" && word != "PREPARING" && word != "NOT SENT TO HYPHA"
        && word != "ANALYSIS FAILED" && word != "ADOPTED" && word != "ADOPTED / AUTO")
        return {};
    const auto entry = catalog.exact.find (word);
    return entry != catalog.exact.end() ? text.substring (0, split + 3) + entry->second : juce::String {};
}

// Compose the two independently catalogued pieces of LEVEL value help
// before the broad "PRE. %1"/"POST. %1" patterns are allowed to take the
// entire line. Constrain this to known help bodies plus known Session notes;
// arbitrary file names and unknown English prose keep their old path.
juce::String translateLevelSessionHelp (const Catalog& catalog, const juce::String& text)
{
    for (const auto& prefix : { juce::String ("PRE. "), juce::String ("POST. "), juce::String ("POST minus PRE. ") })
    {
        if (! text.startsWith (prefix)) continue;
        for (const auto& note : {
                 juce::String ("Latest Session input coverage is not confirmed; MAX TP is a confirmed lower bound and PLR is unavailable."),
                 juce::String ("Session values cover processed audio. The final analysis chunk is pending; MAX TP is a confirmed lower bound and PLR is unavailable.") })
        {
            if (! text.endsWith (" " + note)) continue;
            const auto helpEnd = text.length() - note.length() - 1;
            if (helpEnd <= prefix.length()
                || catalog.exact.find (text.substring (prefix.length(), helpEnd)) == catalog.exact.end())
                continue;
            const auto translatedNote = catalog.exact.find (note);
            bool found = false;
            const auto translatedHelp = exactOrPattern (catalog, text.substring (0, helpEnd), found);
            if (found && translatedNote != catalog.exact.end()) return translatedHelp + translatedNote->second;
        }
    }
    return {};
}

juce::String translateLine (const Catalog& catalog, const juce::String& line)
{
    bool found = false;
    const auto whole = exactOrPattern (catalog, line, found);
    if (found)
        return whole;
    const auto sentences = translateSentences (catalog, line, 0);
    return sentences.isNotEmpty() ? sentences : translateParts (catalog, line, 0);
}
}

Language current() noexcept
{
    return static_cast<Language> (currentLanguage.load (std::memory_order_relaxed));
}

void setCurrent (Language language) noexcept
{
    const auto previous = currentLanguage.exchange (static_cast<int> (language),
                                                    std::memory_order_relaxed);
    if (previous != static_cast<int> (language))
        languageRevision.fetch_add (1u, std::memory_order_relaxed);
}

unsigned int revision() noexcept
{
    return languageRevision.load (std::memory_order_relaxed);
}

void holdLanguage (bool held) noexcept
{
    languageIsHeld.store (held, std::memory_order_relaxed);
}

bool languageHeld() noexcept
{
    return languageIsHeld.load (std::memory_order_relaxed);
}

Language languageForSystem (const juce::String& displayLanguage) noexcept
{
    const auto code = displayLanguage.trim().toLowerCase();
    return code == "ja" || code.startsWith ("ja-") || code.startsWith ("ja_")
        ? Language::japanese : Language::english;
}

juce::String translate (const juce::String& english, Language language)
{
    if (language == Language::english || english.isEmpty())
        return english;
    const auto& catalog = japaneseCatalog();
    if (const auto help = translateLevelSessionHelp (catalog, english); help.isNotEmpty()) return help;
    bool found = false;
    const auto whole = exactOrPattern (catalog, english, found);
    if (found)
        return whole;
    if (const auto ranked = translateRanked (catalog, english); ranked.isNotEmpty())
        return ranked;
    if (const auto stated = translateStateWord (catalog, english); stated.isNotEmpty())
        return stated;
    if (const auto sentences = translateSentences (catalog, english, 0); sentences.isNotEmpty())
        return sentences;
    // A detail built from several lines (a failure, then what was kept) translates line by line.
    if (! english.containsChar ('\n'))
    {
        const auto parts = translateParts (catalog, english, 0);
        if (auto* observer = missObserver.load (std::memory_order_relaxed); observer != nullptr
            && parts == english)
            observer (english);
        return parts;
    }
    juce::StringArray lines;
    lines.addTokens (english, "\n", {});
    for (auto& line : lines)
        line = translateLine (catalog, line);
    return lines.joinIntoString ("\n");
}

juce::String tr (const juce::String& english)
{
    return translate (english, current());
}

void observeMisses (MissObserver observer) noexcept
{
    missObserver.store (observer, std::memory_order_relaxed);
}

bool hasTranslation (const juce::String& english)
{
    bool found = false;
    exactOrPattern (japaneseCatalog(), english, found);
    return found;
}
}
