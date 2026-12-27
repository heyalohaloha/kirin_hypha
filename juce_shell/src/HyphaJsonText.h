#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace hypha::json_text
{
namespace detail
{
// Match the fixed JUCE pin's classic JSON spelling, including the number
// policy that distinguishes a JSON double (1.0) from an integer (1).
inline std::string classicDouble (double value)
{
    if (! std::isfinite (value)) return "null";
    const auto a = std::abs (value);
    const bool scientific = a >= 1.0e6 || a <= 1.0e-5;
    const bool whole = ! scientific && std::trunc (value) == value;
    const int digits = scientific ? 15 : whole ? 1
        : a >= 1.0e5 ? 10 : a >= 1.0e4 ? 11 : a >= 1.0e3 ? 12 : a >= 1.0e2 ? 13
        : a >= 1.0e1 ? 14 : a >= 1.0 ? 15 : a >= 1.0e-1 ? 16 : a >= 1.0e-2 ? 17
        : a >= 1.0e-3 ? 18 : a >= 1.0e-4 ? 19 : 20;
    std::ostringstream stream;
    stream.imbue (std::locale::classic());
    if (scientific) stream << std::scientific;
    else stream << std::fixed;
    stream << std::setprecision (digits) << value;
    auto result = stream.str();
    const auto exponent = result.find_first_of ("eE");
    auto mantissa = result.substr (0, exponent);
    const auto decimal = mantissa.find ('.');
    if (decimal != std::string::npos)
        while (mantissa.size() > decimal + 2 && mantissa.back() == '0') mantissa.pop_back();
    if (exponent == std::string::npos) return mantissa;
    const auto suffix = result.substr (exponent + 1);
    const bool negative = ! suffix.empty() && suffix.front() == '-';
    const auto firstSignificant = suffix.find_first_not_of ("0+-");
    if (firstSignificant == std::string::npos) return mantissa;
    return mantissa + (negative ? "e-" : "e") + suffix.substr (firstSignificant);
}

// JUCE writes DynamicObject/array punctuation, indent and string escaping.
// A double becomes an object only in this private copy; it writes the original
// numeric token, never a quoted decimal, without mutating the caller's var.
class ClassicDoubleToken final : public juce::DynamicObject
{
public:
    explicit ClassicDoubleToken (double v) : value (v) {}
    void writeAsJSON (juce::OutputStream& out, const juce::JSON::FormatOptions&) override
    {
        const auto text = classicDouble (value);
        out.write (text.data(), text.size());
    }
private:
    double value;
};

inline juce::var withClassicNumbers (const juce::var& value)
{
    if (value.isDouble())
        return juce::var (new ClassicDoubleToken (static_cast<double> (value)));
    if (const auto* items = value.getArray())
    {
        juce::Array<juce::var> wire;
        wire.ensureStorageAllocated (items->size());
        for (const auto& item : *items) wire.add (withClassicNumbers (item));
        return juce::var (std::move (wire));
    }
    if (const auto* object = value.getDynamicObject())
    {
        auto copy = std::make_unique<juce::DynamicObject>();
        for (const auto& item : object->getProperties())
            copy->setProperty (item.name, withClassicNumbers (item.value));
        return juce::var (copy.release());
    }
    return value;
}
}

// For existing XML decimal attributes that used JUCE's classic double spelling.
inline juce::String numberToken (double value)
{
    return juce::String (detail::classicDouble (value));
}

inline void writeToStream (juce::OutputStream& out, const juce::var& value,
                           bool allOnOneLine = false, int maximumDecimalPlaces = 15)
{
    juce::JSON::writeToStream (out, detail::withClassicNumbers (value), allOnOneLine, maximumDecimalPlaces);
}

inline juce::String toString (const juce::var& value, bool allOnOneLine = false,
                              int maximumDecimalPlaces = 15)
{
    juce::MemoryOutputStream out { 1024 };
    writeToStream (out, value, allOnOneLine, maximumDecimalPlaces);
    return out.toUTF8();
}
}
