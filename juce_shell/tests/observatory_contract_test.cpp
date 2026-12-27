#include "../src/HyphaObservatoryContract.h"
#include "../src/HyphaMeterContext.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstring>

namespace observatory = hypha::observatory;
namespace meter_context = hypha::meter_context;

namespace
{
constexpr bool overlaps (observatory::Rect first, observatory::Rect second) noexcept
{
    if (! observatory::hasArea (first) || ! observatory::hasArea (second))
        return false;
    return first.x < observatory::right (second)
        && second.x < observatory::right (first)
        && first.y < observatory::bottom (second)
        && second.y < observatory::bottom (first);
}

void verifyLayout (observatory::Role role,
                   observatory::SizePreset preset,
                   observatory::GuidePresence guide)
{
    const auto layout = observatory::shellLayout (role, preset, guide);
    assert (layout.outer.width == preset.width);
    assert (layout.outer.height == preset.height);

    for (const auto rect : std::array {
             layout.header, layout.roleTitle, layout.domainNavigation,
             layout.connectionStatus, layout.body, layout.actions, layout.sizeSelector })
    {
        assert (observatory::hasArea (rect));
        assert (observatory::fitsWithin (rect, preset.width, preset.height));
    }

    assert (! overlaps (layout.roleTitle, layout.domainNavigation));
    assert (! overlaps (layout.domainNavigation, layout.connectionStatus));
    assert (! overlaps (layout.header, layout.body));
    assert (! overlaps (layout.actions, layout.sizeSelector));
    if (observatory::footerFolds (preset.density))
    {
        // 100% and 125%: the footer rail folds into the second header row. The body reaches the
        // bottom margin, and every footer control sits in that row beside the domain cycle.
        assert (! observatory::hasArea (layout.footer));
        assert (observatory::bottom (layout.body)
                == preset.height - observatory::shellMargin (preset.density));
        for (const auto rect : std::array { layout.actions, layout.sizeSelector })
        {
            assert (rect.y == layout.domainNavigation.y);
            assert (observatory::bottom (rect) <= observatory::bottom (layout.header));
            assert (! overlaps (rect, layout.domainNavigation));
            assert (! overlaps (rect, layout.body));
        }
        assert (layout.domainNavigation.width >= 44);
        if (role == observatory::Role::post)
            assert (! overlaps (layout.sizeSelector, layout.observationTarget));
    }
    else
    {
        for (const auto rect : std::array { layout.footer, layout.session })
        {
            assert (observatory::hasArea (rect));
            assert (observatory::fitsWithin (rect, preset.width, preset.height));
        }
        assert (! overlaps (layout.body, layout.footer));
        assert (! overlaps (layout.session, layout.actions));
    }

    if (role == observatory::Role::post)
    {
        assert (observatory::hasArea (layout.observationTarget));
        assert (! overlaps (layout.observationTarget, layout.domainNavigation));
    }
    else
    {
        assert (! observatory::hasArea (layout.observationTarget));
    }

    if (guide == observatory::GuidePresence::present)
    {
        assert (observatory::hasArea (layout.guideRail));
        assert (observatory::fitsWithin (layout.guideRail, preset.width, preset.height));
        assert (! overlaps (layout.guideRail, layout.body));
        assert (! overlaps (layout.guideRail, layout.session));
        if (observatory::footerFolds (preset.density))
        {
            assert (! overlaps (layout.guideRail, layout.domainNavigation));
            assert (! overlaps (layout.guideRail, layout.actions));
        }
        else
        {
            assert (! overlaps (layout.header, layout.guideRail));
            assert (overlaps (layout.guideRail, layout.footer));
        }
    }
    else
    {
        assert (layout.guideRail.width == 0);
        assert (layout.guideRail.height == 0);
    }
}
}

int main()
{
    static_assert (observatory::sizePresets.size() == 5);
    static_assert (observatory::captureRenderScale == 2.0f);
    assert (std::strcmp (observatory::sizePresets[0].label, "100%") == 0);
    assert (std::strcmp (observatory::sizePresets[3].label, "200%") == 0);
    assert (std::strcmp (observatory::sizePresets[4].label, "300%") == 0);
    const auto twoHundredViewport = observatory::displayViewport (observatory::sizePresets[3]);
    const auto threeHundredViewport = observatory::displayViewport (observatory::sizePresets[4]);
    assert (twoHundredViewport.width == 600 && twoHundredViewport.height == 400);
    assert (std::abs (twoHundredViewport.scale - 1.0f) < 0.0001f);
    assert (threeHundredViewport.width == 900 && threeHundredViewport.height == 600);
    assert (std::abs (threeHundredViewport.scale - 1.0f) < 0.0001f);
    const auto freeResizeViewport = observatory::displayViewport (720, 480);
    assert (freeResizeViewport.width == 720 && freeResizeViewport.height == 480);
    assert (std::abs (freeResizeViewport.scale - 1.0f) < 0.0001f);
    assert (observatory::validEditorSize (300, 200));
    assert (observatory::validEditorSize (500, 333));
    assert (observatory::validEditorSize (720, 480));
    assert (observatory::validEditorSize (900, 600));
    assert (! observatory::validEditorSize (720, 400));
    const auto packedFreeSize = observatory::packEditorSize ({ 720, 480 });
    const auto unpackedFreeSize = observatory::unpackEditorSize (packedFreeSize);
    assert (unpackedFreeSize.width == 720 && unpackedFreeSize.height == 480);
    const auto legacySize = observatory::editorSizeFromState (2, 3, 720, 480);
    assert (legacySize.width == 600 && legacySize.height == 400);
    const auto restoredUnsupportedSize = observatory::editorSizeFromState (5, 3, 100000, 200);
    assert (restoredUnsupportedSize.width == 600 && restoredUnsupportedSize.height == 400);
    const auto restoredFreeSize = observatory::editorSizeFromState (3, 3, 720, 480);
    assert (restoredFreeSize.width == 720 && restoredFreeSize.height == 480);
    const auto rejectedStoredSize = observatory::editorSizeFromState (3, 3, 720, 400);
    assert (rejectedStoredSize.width == 600 && rejectedStoredSize.height == 400);
    const auto observatoryHeader = observatory::shellLayout (
        observatory::Role::post, observatory::sizePresets[3],
        observatory::GuidePresence::absent);
    assert (observatoryHeader.connectionStatus.width >= 140);
    assert (observatoryHeader.domainNavigation.width >= 300);
    const auto inspectionLayout = observatory::shellLayout (
        observatory::Role::post, observatory::sizePresets[4],
        observatory::GuidePresence::absent);
    assert (inspectionLayout.body.width > observatoryHeader.body.width);
    assert (inspectionLayout.body.height > observatoryHeader.body.height);

    for (const auto preset : observatory::sizePresets)
    {
        for (const auto role : { observatory::Role::pre, observatory::Role::post })
        {
            verifyLayout (role, preset, observatory::GuidePresence::absent);
            verifyLayout (role, preset, observatory::GuidePresence::present);

            const auto withoutGuide = observatory::shellLayout (
                role, preset, observatory::GuidePresence::absent);
            const auto withGuide = observatory::shellLayout (
                role, preset, observatory::GuidePresence::present);
            assert (withoutGuide.header.x == withGuide.header.x);
            assert (withoutGuide.header.y == withGuide.header.y);
            assert (withoutGuide.header.width == withGuide.header.width);
            assert (withoutGuide.footer.y == withGuide.footer.y);
            assert (withGuide.body.y == withoutGuide.body.y);
            assert (withGuide.body.height == withoutGuide.body.height);
        }
    }

    const auto compact = observatory::visibleContent (
        observatory::Role::post,
        observatory::Density::compact,
        observatory::GuidePresence::absent);
    assert (! compact.domainTabs);
    assert (compact.domainCycle);
    assert (! compact.supportingMetrics);
    assert (! compact.primaryVisual);
    assert (! compact.capture);
    assert (! compact.guideRail);

    const auto focused = observatory::visibleContent (
        observatory::Role::post,
        observatory::Density::focused,
        observatory::GuidePresence::absent);
    assert (! focused.domainTabs);
    assert (focused.domainCycle);
    assert (! focused.supportingMetrics);
    assert (! focused.primaryVisual);
    assert (! focused.axes);

    const auto standard = observatory::visibleContent (
        observatory::Role::post,
        observatory::Density::standard,
        observatory::GuidePresence::present);
    assert (standard.primaryVisual);
    assert (standard.axes);
    assert (! standard.capture);
    assert (standard.guideRail);

    const auto full = observatory::visibleContent (
        observatory::Role::post,
        observatory::Density::observatory,
        observatory::GuidePresence::present);
    assert (full.domainTabs);
    assert (! full.domainCycle);
    assert (full.supportingMetrics);
    assert (full.primaryVisual);
    assert (full.axes);
    assert (full.observationTarget);
    assert (full.reset);
    assert (full.capture);
    assert (full.guideRail);

    const auto pre = observatory::visibleContent (
        observatory::Role::pre,
        observatory::Density::observatory,
        observatory::GuidePresence::present);
    assert (! pre.observationTarget);
    assert (! pre.capture);
    assert (pre.guideRail);

    const auto inspection = observatory::visibleContent (
        observatory::Role::post,
        observatory::Density::inspection,
        observatory::GuidePresence::present);
    assert (inspection.domainTabs);
    assert (inspection.capture);
    static_assert (observatory::footerHeight (observatory::Density::inspection) == 34);
    static_assert (observatory::timeNavigationHeight (
        observatory::Density::inspection) == 38);

    static_assert (observatory::targetAllowed (
        observatory::Role::pre, observatory::ObservationTarget::absolute));
    static_assert (! observatory::targetAllowed (
        observatory::Role::pre, observatory::ObservationTarget::delta));
    static_assert (observatory::targetAllowed (
        observatory::Role::post, observatory::ObservationTarget::delta));
    static_assert (! observatory::domainCapabilities (
        observatory::Role::pre).allows (observatory::Domain::frequency));
    static_assert (! observatory::domainCapabilities (
        observatory::Role::pre).allows (observatory::Domain::reference));
    static_assert (observatory::domainCapabilities (
        observatory::Role::post).allows (observatory::Domain::reference));
    static_assert (observatory::domainFromState (
        observatory::Role::pre,
        observatory::stateValue (observatory::Domain::frequency))
        == observatory::Domain::level);
    static_assert (observatory::domainFromState (
        observatory::Role::pre,
        observatory::stateValue (observatory::Domain::reference))
        == observatory::Domain::level);
    static_assert (observatory::nextDomain (
        observatory::Role::post, observatory::Domain::space)
        == observatory::Domain::measure);
    static_assert (observatory::nextDomain (
        observatory::Role::post, observatory::Domain::measure)
        == observatory::Domain::reference);
    static_assert (observatory::timeRangeFromState (99u)
        == observatory::TimeRange::seconds30);
    static_assert (meter_context::contextFromState (99u)
        == meter_context::MeterContext::twoMix);
    static_assert (meter_context::scaleFromState (99u)
        == meter_context::ScaleMode::focus);
    static_assert (meter_context::initialScaleFor (meter_context::MeterContext::trackStem)
        == meter_context::ScaleMode::wide);
    static_assert (meter_context::loudnessFloor (meter_context::ScaleMode::wide) == -60.0);
    static_assert (meter_context::loudnessFloor (meter_context::ScaleMode::focus) == -36.0);

    for (const auto domain : {
             observatory::Domain::level,
             observatory::Domain::time,
             observatory::Domain::frequency,
             observatory::Domain::space,
             observatory::Domain::reference })
    {
        for (const auto target : {
                 observatory::ObservationTarget::absolute,
                 observatory::ObservationTarget::delta })
        {
            const observatory::NavigationState before {
                domain, target, observatory::GuidePresence::absent
            };
            const auto after = observatory::receiveGuide (before);
            assert (after.domain == before.domain);
            assert (after.target == before.target);
            assert (after.guide == observatory::GuidePresence::present);
        }
    }
}
