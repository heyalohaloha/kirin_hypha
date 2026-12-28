#include "../../src/measure/AutoCurrentItemText.h"
#include <CoreText/CoreText.h>
#include <iostream>
#include <string>

using namespace hypha::measure_face::current_item;
static double width (CFDictionaryRef face, const char* text, CFIndex& length)
{
    auto s = CFStringCreateWithCString (nullptr, text, kCFStringEncodingUTF8);
    if (!s) return -1;
    length = CFStringGetLength (s);
    auto a = CFAttributedStringCreate (nullptr, s, face);
    auto l = CTLineCreateWithAttributedString (a);
    const auto pixels = CTLineGetTypographicBounds (l, nullptr, nullptr, nullptr);
    CFRelease (l); CFRelease (a); CFRelease (s);
    return pixels;
}
int main()
{
    auto font = CTFontCreateUIFontForLanguage (kCTFontUIFontSystem, 12., nullptr);
    const void* keys[] { kCTFontAttributeName };
    const void* vals[] { font };
    const auto face = CFDictionaryCreate (nullptr, keys, vals, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    int count = 0;
    for (std::size_t n=0; n<static_cast<std::size_t>(Item::count); ++n)
        for (bool japanese : {false,true})
        {
            const auto* name=currentName({static_cast<Item>(n),67,181,9},Phase::active,67,181,9);
            if (!name) return 1;
            const auto* copy=japanese?name->ja:name->en;
            CFIndex glyphs=0, unused=0;
            const auto labelWidth=width (face,copy,glyphs);
            const auto withValue=width (face,(std::string (copy)+u8"  1.02 kHz  −12 dBFS").c_str(),unused);
            if (glyphs > (japanese?16:28)) return 2;
            for (double cell : { 104., 244. })
            {
                const auto layout=choosePlacement(true,labelWidth,withValue,cell);
                if ((layout==Placement::hidden)!=(labelWidth>cell)
                    || (layout==Placement::withObservedValues)!=(withValue<=cell)) return 3;
                ++count;
            }
        }
    const Observation witness {Item::Gain,1,2,3};
    if (currentName(witness,Phase::stopped,1,2,3) || currentName(witness,Phase::complete,1,2,3)
        || currentName(witness,Phase::pending,1,2,3) || currentName(witness,Phase::unknown,1,2,3)
        || currentName(witness,Phase::active,9,2,3) || currentName(witness,Phase::active,1,4,3)
        || currentName(witness,Phase::active,1,2,4)
        || currentName({Item::count,1,2,3},Phase::active,1,2,3)
        || choosePlacement (false,20.,30.,104.) != Placement::hidden
        || choosePlacement (true,20.,0.,104.) != Placement::name) return 4;
    if (currentName({Item::Sync,1,4,7},Phase::active,1,4,7) != &names[1]) return 5;
    CFRelease (face); CFRelease (font);
    std::cout << count << " actual CoreText label/slot checks + 11 exact current/old/unknown display contrasts\n";
}
