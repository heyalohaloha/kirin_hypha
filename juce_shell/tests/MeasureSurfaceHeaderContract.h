#pragma once
// Shell header selectors (N948): TRACK, 2MIX and REF stay inside the slot at compact width;
// a roomy slot keeps the normal widths. Included by measure_surface_contract_test.cpp.
namespace {
constexpr auto compactHeaderContract = hypha::surface_presentation::headerSelectors (
    {10, 4, 62, 16}, hypha::observatory::Density::compact, 34, 28, 52, 25);
static_assert (compactHeaderContract[0].width > 0 && compactHeaderContract[1].width > 0
    && compactHeaderContract[2].width > 0);
static_assert (compactHeaderContract[2].x + compactHeaderContract[2].width <= 72);
constexpr auto roomyHeaderContract = hypha::surface_presentation::headerSelectors (
    {10, 4, 180, 16}, hypha::observatory::Density::standard, 34, 28, 52, 25);
static_assert (roomyHeaderContract[0].width == 34 && roomyHeaderContract[1].width == 28
    && roomyHeaderContract[2].width == 52);
}
