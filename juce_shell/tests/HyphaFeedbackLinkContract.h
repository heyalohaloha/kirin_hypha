#pragma once

#include "../src/HyphaFeedbackLink.h"
#include "../src/HyphaTextLookAndFeel.h"

namespace hypha::tests
{
template <class Require>
void verifyFeedbackLinkContract (Require require)
{
    using namespace feedback_link;
    require (available (false) && ! available (true), "feedback never appears or opens during Blind");
    const juce::String label (menuLabel);
    hypha::TextLookAndFeel look;
    const auto paint = [&] (const juce::String& text)
    {
        juce::Image image (juce::Image::ARGB, 300, 26, true);
        juce::Graphics g (image);
        look.drawPopupMenuItem (g, image.getBounds(), false, true, false, false, false,
                                text, {}, nullptr, nullptr);
        return image;
    };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scope (language);
        const auto expected = language == i18n::Language::japanese
            ? juce::String::fromUTF8 ("ご意見・ご要望") : juce::String ("Feedback & Requests");
        require (text_style::shownText (label) == expected, "the drawn caption is exact in either language");
        require (available (false) && ! available (true), "both languages use the same Blind gate");
    }
    {
        const i18n::ScopedLanguage scope (i18n::Language::english);
        const auto painted = paint (label), control = paint ("Feedback   Requests");
        bool different = false;
        for (int y = 0; y < painted.getHeight() && ! different; ++y)
            for (int x = 0; x < painted.getWidth() && ! different; ++x)
                different = painted.getPixelAt (x, y) != control.getPixelAt (x, y);
        require (different, "the popup paints the literal ampersand, unlike the erased control");
    }
    require (url (false, {"1.1.61", "", "", "VST3"})
          == "https://kirinmastering.com/feedback#p=hypha&v=1.1.61&fmt=VST3",
             "English opens the English feedback route");
    require (url (true, {"1.1.61", "macOS 12.7", "Host (vendor) + /", "AU"})
          == "https://kirinmastering.com/ja/feedback#p=hypha&v=1.1.61&os=macOS%2012.7&daw=Host%20%28vendor%29%20%2B%20%2F&fmt=AU",
             "approved facts are encoded in the fragment");
    require (url (false, {"1.1.61&x=z", std::string (81, 'A'), reinterpret_cast<const char*>(u8"Music 日本語"), "AUV3"})
          == "https://kirinmastering.com/feedback#p=hypha", "invalid or unknown facts stay absent");
    require (url (true, {"", "  ", "Host?track=secret", "AAX"})
          == "https://kirinmastering.com/ja/feedback#p=hypha&fmt=AAX", "no injected keys or empty values");
    require (url (true, {"", "", "REAPER", ""})
           == "https://kirinmastering.com/ja/feedback#p=hypha&daw=REAPER", "DAW name without an invented version");
    require (url (true, {"", "", {}, ""})
           == "https://kirinmastering.com/ja/feedback#p=hypha", "unrecognized DAW gets no key");
    for (const auto format : { "VST3", "CLAP" })
        require (url (false, {"", "", "", format}).find (std::string ("&fmt=") + format) != std::string::npos,
                 "known format");
}
}
