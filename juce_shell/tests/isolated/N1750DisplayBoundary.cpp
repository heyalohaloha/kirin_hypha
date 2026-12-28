// clang++ -std=c++17 -Ijuce_shell/src juce_shell/tests/isolated/N1750DisplayBoundary.cpp
#include "HyphaDisplayDecimal.h"

#include <cstdio>
#include <string>

namespace
{
int failures = 0;

void check (double value, int places, const char* wanted, const char* what)
{
    char text[32] {};
    std::snprintf (text, sizeof (text), "%.*f", places, hypha::display_decimal::rounded (value, places));
    if (std::string (text) != wanted)
    {
        ++failures;
        std::printf ("FAIL %s: wanted %s shown %s\n", what, wanted, text);
    }
}
} // namespace

int main()
{
    check (0.05, 1, "0.1", "double 0.05");
    check (0.15, 1, "0.2", "double 0.15");
    check (39.995, 2, "40.00", "double 39.995");
    check (-0.05, 1, "-0.1", "double -0.05");
    check (-0.04, 1, "0.0", "double -0.04");
    check (-0.0, 1, "0.0", "double -0.0");
    check (0.05f, 1, "0.1", "float 0.05");
    check (0.15f, 1, "0.2", "float 0.15");
    // The nearest float to 39.995 is 39.99499893..., which is below the midpoint.
    check (39.995f, 2, "39.99", "float 39.995");
    check (-0.05f, 1, "-0.1", "float -0.05");
    check (-0.04f, 1, "0.0", "float -0.04");
    std::printf ("display boundary: %d failures of 11\n", failures);
    return failures == 0 ? 0 : 1;
}
