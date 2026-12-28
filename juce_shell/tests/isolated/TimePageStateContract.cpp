#include "../../src/HyphaAnalysisNavigation.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace hypha::analysis_navigation;
int main()
{
    const std::array<Page, 6> pages {Page::meters, Page::run, Page::perceptual,
        Page::absolute, Page::spectrum, Page::attack};
    const std::array<Page, 6> expected {Page::meters, Page::run, Page::perceptual,
        Page::absolute, Page::meters, Page::meters};
    unsigned checks = 0;
    for (std::size_t i = 0; i < pages.size(); ++i)
    {
        if (readSavedTimePage (savedTimePage (pages[i])) != expected[i]) return EXIT_FAILURE;
        ++checks;
    }
    for (const auto malformed : {"", "RUN", " run", "run ", "spectrum", "drum", "1", "live\n",
                                 "reference", "BLIND", "SIGNAL", "keep", "legacy", "past result"})
    {
        if (readSavedTimePage (malformed) != Page::meters) return EXIT_FAILURE;
        ++checks;
    }
    std::cout << checks << " passive TIME page save/restore cases\n";
}
