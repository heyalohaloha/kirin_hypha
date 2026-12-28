#pragma once

#include <array>
#include <string_view>

namespace hypha::analysis_navigation
{
enum class Page
{
    meters,
    run,
    attack,
    spectrum,
    perceptual,
    absolute
};

// 1.1.60 closes DRUM's public entry only. Retain its internal page value,
// measurements and native contract tests for a future product surface.
inline constexpr bool drumEntryInRelease = false;

constexpr bool publicDrumAvailable (bool contextAllowsDrum) noexcept
{
    return drumEntryInRelease && contextAllowsDrum;
}

constexpr Page publicPage (Page page, bool contextAllowsDrum = true) noexcept
{
    return page == Page::attack && ! publicDrumAvailable (contextAllowsDrum) ? Page::meters : page;
}

constexpr bool isAnalysis (Page page) noexcept
{
    return page == Page::attack || page == Page::spectrum
        || page == Page::perceptual || page == Page::absolute;
}

// TIME has four factual readings. FREQ remains a first-level domain because frequency is an
// independent observation axis, while these four readings all explain change through time.
constexpr std::array<Page, 5> timePages {
    Page::meters, Page::run, Page::attack, Page::perceptual, Page::absolute
};

constexpr bool isTimePage (Page page) noexcept
{
    return page == Page::meters || page == Page::run || page == Page::attack
        || page == Page::perceptual || page == Page::absolute;
}

// Only the public, passive TIME view belongs to the project. The saved code
// selects a display, not activity or cached measurement data.
constexpr const char* savedTimePage (Page page) noexcept
{
    return page == Page::run ? "run" : page == Page::perceptual ? "sharp"
         : page == Page::absolute ? "live" : "history";
}
constexpr Page readSavedTimePage (std::string_view code) noexcept
{
    return code == "run" ? Page::run : code == "sharp" ? Page::perceptual
         : code == "live" ? Page::absolute : Page::meters;
}

constexpr Page nextTimePage (Page page) noexcept
{
    return page == Page::meters ? Page::run
         : page == Page::run ? Page::attack
         : page == Page::attack ? Page::perceptual
         : page == Page::perceptual ? Page::absolute : Page::meters;
}

constexpr Page stepPublicTimePage (Page current, int direction, bool contextAllowsDrum = true) noexcept
{
    const auto start = publicPage (current, contextAllowsDrum);
    int index = 0;
    constexpr auto count = static_cast<int> (timePages.size());
    for (int i = 0; i < count; ++i)
        if (timePages[i] == start) { index = i; break; }
    for (int i = 0; i < count; ++i)
    {
        index = (index + (direction < 0 ? -1 : 1) + count) % count;
        const auto page = timePages[index];
        if (publicPage (page, contextAllowsDrum) == page) return page;
    }
    return Page::meters;
}

constexpr const char* timePageLabel (Page page) noexcept
{
    return page == Page::meters ? "HISTORY"
         : page == Page::run ? "RUN"
         : page == Page::attack ? "DRUM"
         : page == Page::perceptual ? "SHARP"
         : page == Page::absolute ? "LIVE" : "";
}

// ATTACK, FREQ, SHARP, and LIVE are views inside one owned Analysis slot. HISTORY and RUN are
// read-only projections of the existing meter history and do not own that slot.
constexpr bool releasesSlot (Page previous, Page next) noexcept
{
    return isAnalysis (previous) && ! isAnalysis (next);
}

static_assert (timePages.size() == 5u);
static_assert (nextTimePage (Page::absolute) == Page::meters);
static_assert (! isTimePage (Page::spectrum));
}
