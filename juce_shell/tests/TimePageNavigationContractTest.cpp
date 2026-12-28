#include "TimePageNavigationContractTest.h"

#include "../src/HyphaLanguage.h"
#include "../src/HyphaTimePageNavigation.h"
#include "../src/HyphaTheme.h"

#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
namespace
{
void require (bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::cerr << "TIME page navigation contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_TIME_NAV_REQUIRE(expression) require ((expression), #expression, __LINE__)

juce::Image render (TimePageNavigation& navigation)
{
    juce::Image image (juce::Image::ARGB, navigation.getWidth(), navigation.getHeight(), true);
    image.clear (image.getBounds(), BG);
    juce::Graphics graphics (image);
    navigation.paintEntireComponent (graphics, true);
    return image;
}

int differentPixels (const juce::Image& left, const juce::Image& right)
{
    KIRIN_TIME_NAV_REQUIRE (left.getBounds() == right.getBounds());
    auto count = 0;
    for (auto y = 0; y < left.getHeight(); ++y)
        for (auto x = 0; x < left.getWidth(); ++x)
            count += left.getPixelAt (x, y).getARGB() != right.getPixelAt (x, y).getARGB();
    return count;
}

int visiblePixels (const juce::Image& image)
{
    auto count = 0;
    for (auto y = 0; y < image.getHeight(); ++y)
        for (auto x = 0; x < image.getWidth(); ++x)
            count += image.getPixelAt (x, y).getARGB() != BG.getARGB();
    return count;
}

// HISTORY / RUN / SHARP / LIVE are names: the tabs look the same in both languages, at every size.
void verifyNamesKeepTheirSpelling()
{
    using Page = analysis_navigation::Page;
    KIRIN_TIME_NAV_REQUIRE (juce::String (analysis_navigation::timePageLabel (Page::meters)) == "HISTORY");
    for (const bool direct : { true, false })
        for (const auto page : { Page::meters, Page::run, Page::perceptual, Page::absolute })
        {
            const auto shown = [direct, page] (i18n::Language language)
            {
                const i18n::ScopedLanguage scope (language);
                TimePageNavigation navigation;
                navigation.setPresentationContext (direct ? presentation::forEditor (900, 600)
                                                          : presentation::forEditor (300, 200));
                navigation.setSize (direct ? 640 : 72, 24);
                navigation.setDirect (direct);
                navigation.setRunAvailable (true);
                navigation.setPage (page);
                return render (navigation);
            };
            const auto english = shown (i18n::Language::english);
            KIRIN_TIME_NAV_REQUIRE (visiblePixels (english) > 50);
            KIRIN_TIME_NAV_REQUIRE (differentPixels (english, shown (i18n::Language::japanese)) == 0);
        }
}
}

void verifyTimePageNavigationContract()
{
    verifyNamesKeepTheirSpelling();
    using Page = analysis_navigation::Page;
    KIRIN_TIME_NAV_REQUIRE (analysis_navigation::timePages.size() == 5u);
    for (const auto page : { Page::meters, Page::run, Page::attack,
                             Page::perceptual, Page::absolute })
        KIRIN_TIME_NAV_REQUIRE (analysis_navigation::isTimePage (page));
    KIRIN_TIME_NAV_REQUIRE (! analysis_navigation::isTimePage (Page::spectrum));
    KIRIN_TIME_NAV_REQUIRE (juce::String (analysis_navigation::timePageLabel (Page::attack)) == "DRUM");
    auto page = Page::meters;
    for (const auto expected : { Page::run, Page::attack, Page::perceptual,
                                 Page::absolute, Page::meters })
    {
        page = analysis_navigation::nextTimePage (page);
        KIRIN_TIME_NAV_REQUIRE (page == expected);
    }
    KIRIN_TIME_NAV_REQUIRE (
        juce::String (analysis_navigation::timePageLabel (Page::spectrum)).isEmpty());

    TimePageNavigation navigation;
    navigation.setPresentationContext (presentation::forEditor (600, 400));
    navigation.setSize (322, 24);
    navigation.setDirect (true);
    KIRIN_TIME_NAV_REQUIRE (! analysis_navigation::drumEntryInRelease);
    KIRIN_TIME_NAV_REQUIRE (navigation.visibleDirectTabCount() == 4);
    navigation.setRunAvailable (true);
    KIRIN_TIME_NAV_REQUIRE (navigation.visibleDirectTabCount() == 4);
    navigation.setDrumAvailable (true); // TRACK must not reopen the shipped feature.
    KIRIN_TIME_NAV_REQUIRE (navigation.visibleDirectTabCount() == 4);
    navigation.setPage (Page::attack);
    KIRIN_TIME_NAV_REQUIRE (navigation.page() == Page::meters);
    const auto history = render (navigation);
    navigation.setPage (Page::perceptual);
    KIRIN_TIME_NAV_REQUIRE (differentPixels (history, render (navigation)) > 20);

    const auto outputPath = juce::SystemStats::getEnvironmentVariable (
        "KIRIN_UI_TIME_NAV_OUTPUT", {});
    if (outputPath.isNotEmpty())
    {
        auto output = juce::File (outputPath).createOutputStream();
        KIRIN_TIME_NAV_REQUIRE (output != nullptr);
        KIRIN_TIME_NAV_REQUIRE (juce::PNGImageFormat().writeImageToStream (history, *output));
    }

    navigation.setDirect (false);
    navigation.setPresentationContext (presentation::forEditor (300, 200));
    navigation.setSize (72, 24);
    KIRIN_TIME_NAV_REQUIRE (navigation.visibleDirectTabCount() == 0);
    const auto* cycle = dynamic_cast<juce::TextButton*> (navigation.findChildWithID ("time-page-cycle"));
    const auto* drum = navigation.findChildWithID ("time-page-drum");
    KIRIN_TIME_NAV_REQUIRE (cycle != nullptr && drum != nullptr && ! drum->isVisible());
    KIRIN_TIME_NAV_REQUIRE (visiblePixels (render (navigation)) > 50);
    for (const bool track : { true, false })
    {
        navigation.setPage (Page::meters);
        navigation.setDrumAvailable (track);
        auto expectedShortcut = Page::meters;
        for (const auto expected : { Page::run, Page::perceptual, Page::absolute, Page::meters })
        {
            cycle->onClick(); // The actual TIME detail control used by compact windows.
            KIRIN_TIME_NAV_REQUIRE (navigation.page() == expected && ! drum->isVisible());
            expectedShortcut = analysis_navigation::stepPublicTimePage (expectedShortcut, 1, track);
            KIRIN_TIME_NAV_REQUIRE (expectedShortcut == expected);
        }
        KIRIN_TIME_NAV_REQUIRE (analysis_navigation::stepPublicTimePage (Page::perceptual, -1, track) == Page::run);
        KIRIN_TIME_NAV_REQUIRE (analysis_navigation::publicPage (Page::attack, track) == Page::meters);
    }
    KIRIN_TIME_NAV_REQUIRE (meter_context::drumAttackAvailable (meter_context::MeterContext::trackStem));
    KIRIN_TIME_NAV_REQUIRE (! meter_context::drumAttackAvailable (meter_context::MeterContext::twoMix));
}
}
