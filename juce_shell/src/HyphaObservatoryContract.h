#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "HyphaObservatoryResizeContract.h"

// Pure C++ contract for the Hypha Observatory parent shell.
//
// This layer owns responsive anatomy and navigation facts only. It deliberately has no JUCE,
// measurement, pairing, filesystem, or transport dependency. PRE and POST therefore consume the
// same geometry without making Guide delivery or optional Analysis part of the audio boundary.
namespace hypha::observatory
{
enum class Role
{
    pre,
    post,
};

enum class Domain
{
    level,
    time,
    frequency,
    space,
    reference,
    measure,
};

enum class ObservationTarget
{
    absolute,
    delta,
};

enum class TimeRange
{
    seconds30,
    minutes2,
    minutes10,
    hours2,
    hours24,
};

enum class GuidePresence
{
    absent,
    present,
};

enum class ConnectionState
{
    source,
    unpaired,
    waiting,
    paired,
};

constexpr float captureRenderScale = 2.0f;

struct Rect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

constexpr int right (Rect rect) noexcept
{
    return rect.x + rect.width;
}

constexpr int bottom (Rect rect) noexcept
{
    return rect.y + rect.height;
}

constexpr bool hasArea (Rect rect) noexcept
{
    return rect.width > 0 && rect.height > 0;
}

constexpr bool fitsWithin (Rect rect, int width, int height) noexcept
{
    return rect.x >= 0 && rect.y >= 0
        && right (rect) <= width && bottom (rect) <= height;
}

constexpr int shellMargin (Density density) noexcept
{
    switch (density)
    {
        case Density::compact:     return 4;
        case Density::focused:     return 6;
        case Density::standard:    return 8;
        case Density::observatory: return 10;
        case Density::inspection:  return 14;
    }
    return 4;
}

constexpr int headerHeight (Density density) noexcept
{
    switch (density)
    {
        case Density::compact:     return 46;
        case Density::focused:     return 50;
        case Density::standard:    return 56;
        case Density::observatory: return 64;
        case Density::inspection:  return 80;
    }
    return 30;
}

constexpr int footerHeight (Density density) noexcept
{
    // One stable control rail. Status text appears in the same rail only when it is actionable.
    switch (density)
    {
        case Density::compact: return 24;
        case Density::focused: return 26;
        case Density::standard: return 28;
        case Density::observatory: return 30;
        case Density::inspection: return 34;
    }
    return 44;
}

constexpr int timeNavigationHeight (Density density) noexcept
{
    switch (density)
    {
        case Density::compact:     return 24;
        case Density::focused:     return 26;
        case Density::standard:    return 28;
        case Density::observatory: return 30;
        case Density::inspection:  return 38;
    }
    return 24;
}

constexpr int timeScaleWidth (Density density) noexcept
{
    return density == Density::compact ? 60 : density == Density::focused ? 68
         : density == Density::inspection ? 100 : 76;
}

constexpr int timeRangeWidth (Density density) noexcept
{
    return density == Density::inspection ? 144
         : density == Density::observatory ? 112 : density == Density::standard ? 96 : 0;
}

/// LEVEL's upper-three plus middle-five plate is deliberately subordinate to its 60 s history.
/// The input is the previous plate allocation; three fifths implements the approved ~60% height.
constexpr int compressedLevelMetricsHeight (int previousHeight) noexcept
{
    return (previousHeight * 3 + 2) / 5;
}

static_assert (footerHeight (Density::observatory) == 30);
static_assert (compressedLevelMetricsHeight (150) == 90);

constexpr int guideContextWidth (Density density, GuidePresence presence) noexcept
{
    if (presence == GuidePresence::absent)
        return 0;

    switch (density)
    {
        case Density::compact:     return 74;
        case Density::focused:     return 82;
        case Density::standard:    return 96;
        case Density::observatory: return 112;
        case Density::inspection:  return 144;
    }
    return 18;
}

struct ShellLayout
{
    Rect outer;
    Rect header;
    Rect roleTitle;
    Rect domainNavigation;
    Rect contextSelector;
    Rect connectionStatus;
    Rect guideRail;
    Rect body;
    Rect footer;
    Rect observationTarget;
    Rect session;
    Rect actions;
    Rect sizeSelector;
};

// The compact meter sizes (100% and 125%) fold the footer rail into the second header row, so the
// body gains the rail's height. Each footer control keeps a place there, right to left: target,
// size, actions and guide; the domain cycle takes the rest. Status lines (feedback, a running
// capture, WAITING and the like) are shown in a strip over the body's bottom edge instead
// (statusStripBounds).
constexpr bool footerFolds (Density density) noexcept
{
    return density == Density::compact || density == Density::focused;
}

constexpr ShellLayout foldFooter (ShellLayout layout, Role role, Density density,
                                  GuidePresence guide, int margin, int gap) noexcept
{
    const bool compact = density == Density::compact;
    const int y = layout.domainNavigation.y, height = layout.domainNavigation.height;
    const int targetWidth = role == Role::post ? (compact ? 44 : 52) : 0;
    const int sizeWidth = compact ? 36 : 40, actionWidth = compact ? 96 : 104;
    const int guideWidth = guide == GuidePresence::present ? (compact ? 60 : 66) : 0;
    int edge = right (layout.header) - targetWidth;
    layout.observationTarget = { edge, y, targetWidth, height };
    edge -= (targetWidth > 0 ? gap : 0) + sizeWidth;
    layout.sizeSelector = { edge, y, sizeWidth, height };
    edge -= gap + actionWidth;
    layout.actions = { edge, y, actionWidth, height };
    edge -= guideWidth > 0 ? gap + guideWidth : 0;
    layout.guideRail = { edge, y, guideWidth, guideWidth > 0 ? height : 0 };
    edge -= gap;
    layout.domainNavigation = { layout.header.x, y, edge - layout.header.x, height };
    layout.session = { edge, y, 0, height };
    layout.footer = { margin, layout.outer.height - margin, layout.outer.width - 2 * margin, 0 };
    layout.body.height = layout.outer.height - margin - layout.body.y;
    return layout;
}

constexpr ShellLayout shellLayout (Role role,
                                   SizePreset preset,
                                   GuidePresence guide) noexcept
{
    const int margin = shellMargin (preset.density);
    const int gap = preset.density == Density::compact ? 2 : 4;
    const int headerH = headerHeight (preset.density);
    const int footerH = footerHeight (preset.density);
    const int guideWidth = guideContextWidth (preset.density, guide);
    const Rect header { margin, margin, preset.width - 2 * margin, headerH };
    const int titleWidth = preset.density == Density::compact ? 100
                         : preset.density == Density::focused ? 116
                         : preset.density == Density::standard ? 132
                         : preset.density == Density::inspection ? 190 : 148;
    // The external connection controls reserve LED, text, spacing and a 28 px menu hit target.
    // The compact slot is wider because it cannot borrow space through scaling: even a PRE named
    // "PAIR" must remain visibly distinct from the adjacent down-arrow at 300 x 200.
    const int statusWidth = preset.density == Density::compact ? 112
                          : preset.density == Density::inspection ? 224
                          : preset.density == Density::observatory ? 154 : 118;
    const int rowHeight = header.height / 2;
    const Rect roleTitle { header.x, header.y, titleWidth, rowHeight };
    const Rect connectionStatus {
        right (header) - statusWidth, header.y, statusWidth, rowHeight
    };
    const int targetWidth = role == Role::post
        ? (preset.density == Density::compact ? 58
           : preset.density == Density::focused ? 68
           : preset.density == Density::standard ? 76
           : preset.density == Density::observatory ? 116 : 140) : 0;
    const Rect observationTarget {
        right (header) - targetWidth, header.y + rowHeight,
        targetWidth, header.height - rowHeight
    };
    const Rect domainNavigation {
        header.x, header.y + rowHeight,
        header.width - targetWidth - (targetWidth > 0 ? gap : 0),
        header.height - rowHeight
    };
    const Rect contextSelector { right (roleTitle) + gap, header.y,
        connectionStatus.x - gap - (right (roleTitle) + gap), rowHeight };

    const int bodyTop = bottom (header) + gap;
    const Rect footer {
        margin,
        preset.height - margin - footerH,
        preset.width - 2 * margin,
        footerH
    };
    const Rect body {
        margin,
        bodyTop,
        preset.width - 2 * margin,
        footer.y - gap - bodyTop
    };

    const int actionWidth = preset.density == Density::compact ? 104
                          : preset.density == Density::focused ? 112
                          : preset.density == Density::standard ? 132
                          : preset.density == Density::inspection ? (role == Role::post ? 460 : 290)
                          : (role == Role::post ? 350 : 250);
    const int sizeWidth = preset.density == Density::compact ? 44
                        : preset.density == Density::focused ? 46
                        : preset.density == Density::standard ? 50
                        : preset.density == Density::observatory ? 56 : 66;
    const Rect sizeSelector {
        right (footer) - sizeWidth, footer.y, sizeWidth, footer.height
    };
    const Rect actions {
        sizeSelector.x - gap - actionWidth, footer.y, actionWidth, footer.height
    };
    const Rect guideRail = guide == GuidePresence::present
        ? Rect { footer.x, footer.y, guideWidth, footer.height }
        : Rect { footer.x, footer.y, 0, 0 };
    const int sessionX = hasArea (guideRail) ? right (guideRail) + gap : footer.x;
    const Rect session {
        sessionX, footer.y, actions.x - gap - sessionX, footer.height
    };

    const ShellLayout unfolded { { 0, 0, preset.width, preset.height }, header, roleTitle,
        domainNavigation, contextSelector, connectionStatus, guideRail, body, footer,
        observationTarget, session, actions, sizeSelector };
    return footerFolds (preset.density)
        ? foldFooter (unfolded, role, preset.density, guide, margin, gap) : unfolded;
}

struct VisibleContent
{
    bool domainTabs = false;
    bool domainCycle = false;
    bool supportingMetrics = false;
    bool primaryVisual = false;
    bool axes = false;
    bool observationTarget = false;
    bool reset = true;
    bool capture = false;
    bool guideRail = false;
};

constexpr VisibleContent visibleContent (Role role,
                                         Density density,
                                         GuidePresence guide) noexcept
{
    const bool compactMeter = density == Density::compact || density == Density::focused;
    const bool singleDomainControl = compactMeter;
    const bool visual = density == Density::standard
                     || isFullDensity (density);
    const bool full = isFullDensity (density);
    return {
        ! singleDomainControl,
        singleDomainControl,
        ! compactMeter,
        visual,
        visual,
        role == Role::post,
        true,
        role == Role::post && full,
        guide == GuidePresence::present,
    };
}

constexpr bool targetAllowed (Role role, ObservationTarget target) noexcept
{
    return role == Role::post || target == ObservationTarget::absolute;
}

// SPACE and REF own their own factual comparison models. Neither reuses POST/PRE subtraction.
constexpr bool targetAllowed (Role role, Domain domain, ObservationTarget target) noexcept
{
    return targetAllowed (role, target)
        && ((domain != Domain::space && domain != Domain::reference && domain != Domain::measure)
            || target == ObservationTarget::absolute);
}

constexpr ObservationTarget effectiveTarget (Role role,
                                               Domain domain,
                                               ObservationTarget preferred) noexcept
{
    return targetAllowed (role, domain, preferred)
        ? preferred : ObservationTarget::absolute;
}

struct DomainCapabilities
{
    bool level = true;
    bool time = true;
    bool frequency = false;
    bool space = true;
    bool reference = false;
    bool measure = false;

    constexpr bool allows (Domain domain) const noexcept
    {
        switch (domain)
        {
            case Domain::level:     return level;
            case Domain::time:      return time;
            case Domain::frequency: return frequency;
            case Domain::space:     return space;
            case Domain::reference: return reference;
            case Domain::measure:   return measure;
        }
        return false;
    }
};

constexpr DomainCapabilities domainCapabilities (Role role) noexcept
{
    return { true, true, role == Role::post, true, role == Role::post, role == Role::post };
}

constexpr Domain sanitizeDomain (Role role, Domain requested) noexcept
{
    return domainCapabilities (role).allows (requested) ? requested : Domain::level;
}

constexpr Domain nextDomain (Role role, Domain current) noexcept
{
    auto candidate = current;
    for (int attempts = 0; attempts < 6; ++attempts)
    {
        candidate = candidate == Domain::level ? Domain::time
                  : candidate == Domain::time ? Domain::frequency
                  : candidate == Domain::frequency ? Domain::space
                  : candidate == Domain::space ? Domain::measure
                  : candidate == Domain::measure ? Domain::reference : Domain::level;
        if (domainCapabilities (role).allows (candidate))
            return candidate;
    }
    return Domain::level;
}

constexpr std::uint8_t stateValue (Domain value) noexcept
{
    return static_cast<std::uint8_t> (value);
}

constexpr std::uint8_t stateValue (ObservationTarget value) noexcept
{
    return static_cast<std::uint8_t> (value);
}

constexpr std::uint8_t stateValue (TimeRange value) noexcept
{
    return static_cast<std::uint8_t> (value);
}

constexpr Domain domainFromState (Role role, std::uint8_t value) noexcept
{
    const auto decoded = value <= stateValue (Domain::measure)
        ? static_cast<Domain> (value) : Domain::level;
    return sanitizeDomain (role, decoded);
}

constexpr ObservationTarget targetFromState (Role role, std::uint8_t value) noexcept
{
    const auto decoded = value <= stateValue (ObservationTarget::delta)
        ? static_cast<ObservationTarget> (value) : ObservationTarget::absolute;
    return targetAllowed (role, decoded) ? decoded : ObservationTarget::absolute;
}

constexpr TimeRange timeRangeFromState (std::uint8_t value) noexcept
{
    return value <= stateValue (TimeRange::hours24)
        ? static_cast<TimeRange> (value) : TimeRange::seconds30;
}

struct NavigationState
{
    Domain domain = Domain::level;
    ObservationTarget target = ObservationTarget::absolute;
    GuidePresence guide = GuidePresence::absent;
};

// Receiving a Guide publishes context only. It cannot select a domain or change POST/Delta.
constexpr NavigationState receiveGuide (NavigationState current) noexcept
{
    current.guide = GuidePresence::present;
    return current;
}

static_assert (shellLayout (Role::post, sizePresets[3], GuidePresence::absent)
                   .connectionStatus.width >= 140);
static_assert (shellLayout (Role::post, sizePresets[0], GuidePresence::absent)
                   .connectionStatus.width >= 112);
static_assert (! hasArea (shellLayout (Role::post, sizePresets[0],
                                       GuidePresence::absent).guideRail));
static_assert (hasArea (shellLayout (Role::post, sizePresets[0],
                                    GuidePresence::present).guideRail));
static_assert (! targetAllowed (Role::pre, ObservationTarget::delta));
static_assert (targetAllowed (Role::post, ObservationTarget::delta));
static_assert (! targetAllowed (Role::post, Domain::space, ObservationTarget::delta));
static_assert (! targetAllowed (Role::post, Domain::reference, ObservationTarget::delta));
static_assert (effectiveTarget (Role::post, Domain::space, ObservationTarget::delta)
               == ObservationTarget::absolute);
static_assert (! domainCapabilities (Role::pre).allows (Domain::frequency));
static_assert (domainCapabilities (Role::post).allows (Domain::frequency));
static_assert (! domainCapabilities (Role::pre).allows (Domain::reference));
static_assert (domainCapabilities (Role::post).allows (Domain::reference));
static_assert (stateValue (Domain::reference) == 4 && stateValue (Domain::measure) == 5);
static_assert (domainFromState (Role::post, stateValue (Domain::measure)) == Domain::measure);
static_assert (domainFromState (Role::pre, stateValue (Domain::measure)) == Domain::level);
static_assert (nextDomain (Role::pre, Domain::time) == Domain::space);
}
#include "HyphaSavedDomain.h"
