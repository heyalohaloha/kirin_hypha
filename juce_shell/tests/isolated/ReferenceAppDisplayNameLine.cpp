#include "../../src/HyphaReferenceAppNameLine.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

using hypha::reference_ui::oneLineAppDisplayName;

template<std::size_t n>
std::string shown (const std::array<char, n>& source)
{
    return { source.begin(), std::find (source.begin(), source.end(), '\0') };
}

int main (int argc, char** argv)
{
    const bool compareOld = argc == 2 && std::string_view (argv[1]) == "before";
    const auto which = [compareOld] (const auto& source) {
        // v39i selectedAppName decodes the bounded name directly; its
        // supplementary-glyph display step does not alter line boundaries.
        return shown (compareOld ? source : oneLineAppDisplayName (source));
    };
    struct Case { const char* title; const char* incoming; const char* expected; };
    const std::array<Case, 14> cases {{
        {"common name stable", "Test audio app", "Test audio app"},
        {"embedded LF", "Kirin\nPlayer", "Kirin Player"},
        {"embedded CR", "Kirin\rPlayer", "Kirin Player"},
        {"ordinary CRLF", "Kirin\r\nPlayer", "Kirin Player"},
        {"tab and duplicate separator spaces", "Kirin\t \n  Player", "Kirin Player"},
        {"Japanese hard line separator", u8"音楽\u2028プレーヤー", u8"音楽 プレーヤー"},
        {"Unicode paragraph separator", u8"音楽\u2029プレーヤー", u8"音楽 プレーヤー"},
        {"Unicode next line", u8"音楽\u0085プレーヤー", u8"音楽 プレーヤー"},
        {"emoji retained before platform draw-safety conversion", u8"Audio 🎧\nPlayer", u8"Audio 🎧 Player"},
        {"valid RTL order unchanged", u8"موسيقى\nKirin", u8"موسيقى Kirin"},
        {"long app name preserved for tooltip and menu", "Name with Audio Suite and many descriptive terms which must still be readable\tThe End", "Name with Audio Suite and many descriptive terms which must still be readable The End"},
        {"separator-only goes back to existing empty choice presentation", u8"\n\u2028\r\t", ""},
        {"newline groups on the edge do not insert a second label", "\nAudio\r\n", "Audio"},
        {"empty valid input stays empty", "", ""},
    }};
    int count = 0, fail = 0;
    for (const auto& testCase : cases)
    {
        std::array<char, 192> blob {};
        const auto raw = std::string_view (testCase.incoming);
        if (raw.size() >= blob.size()) return 60;
        std::copy (raw.begin(), raw.end(), blob.begin());
        const auto saved = blob;
        const auto correct = which (blob) == testCase.expected && blob == saved;
        std::printf ("%s %s\n", correct ? "PASS" : "FAIL", testCase.title);
        ++count;
        fail += ! correct;
    }
    const auto verify = [&] (const char* title, bool ok) {
        std::printf ("%s %s\n", ok ? "PASS" : "FAIL", title);
        ++count; fail += ! ok;
    };
    const std::array<char, 5> fullWithoutTerminator { 'A', 'p', 'p', 'X', 'Y' };
    verify ("exactly full existing bounded bytes, no extra read", which (fullWithoutTerminator) == "AppXY");
    const std::array<char, 5> oldAfterTerminator { 'N', 0, 'O', 'L', 'D' };
    verify ("fresh snapshot never retains bytes past its terminator", which (oldAfterTerminator) == "N");
    const std::array<char, 5> fullWithBreak { 'A', '\n', 'B', 'C', 'D' };
    verify ("first line remains valid at full allocated width", which (fullWithBreak) == "A BCD");
    std::array<char, 1> oneLetter {'A'};
    verify ("single full element without overread", which (oneLetter) == "A");
    std::array<char, 0> zeroLength {};
    verify ("no available byte is safe", which (zeroLength).empty());
    std::printf ("cases=%d fail=%d\n", count, fail);
    assert (fail == 0);
    return fail ? 42 : 0;
}
