#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <locale>
#include <optional>
#include <sstream>

namespace hypha::state_decimal
{
// Old JUCE XML could persist one decimal comma. Accept that complete token,
// not a grouped or partial number; a missing/malformed attribute is not zero.
inline std::optional<double> parse (const juce::String& text)
{
    auto input = text.toStdString();
    if (input.empty() || input.size() > 64) return {};
    auto takeDigits = [&](std::size_t& i) {
        const auto start = i;
        while (i < input.size() && input[i] >= '0' && input[i] <= '9') ++i;
        return i != start;
    };
    std::size_t i = 0;
    if (input[i] == '+' || input[i] == '-') ++i;
    if (! takeDigits (i)) return {};
    if (i < input.size() && (input[i] == '.' || input[i] == ','))
    {
        input[i++] = '.';
        if (! takeDigits (i)) return {};
    }
    const auto mantissaEnd = i;
    if (i < input.size() && (input[i] == 'e' || input[i] == 'E'))
    {
        ++i;
        if (i < input.size() && (input[i] == '+' || input[i] == '-')) ++i;
        if (! takeDigits (i)) return {};
    }
    if (i != input.size()) return {};
    std::istringstream stream (input);
    stream.imbue (std::locale::classic());
    double value {};
    if (! (stream >> value) || ! std::isfinite (value) || stream.peek() != std::char_traits<char>::eof()) return {};
    if (value == 0.0 && input.find_first_of ("123456789") < mantissaEnd) return {};
    return value;
}

}
