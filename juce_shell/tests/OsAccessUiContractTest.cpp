#include <memory>
#include <utility>
#include "OsAccessUiContractTest.h"

#include "../src/HyphaObservatoryView.h"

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
    std::cerr << "OS access UI contract failed at line " << line
              << ": " << expression << '\n';
    std::exit (EXIT_FAILURE);
}

#define KIRIN_OS_ACCESS_REQUIRE(expression) require ((expression), #expression, __LINE__)
}

void verifyOsAccessUiContract()
{
    const std::unique_ptr<observatory::View> observatoryHeap (new observatory::View(observatory::Role::post));
    auto& observatory = *observatoryHeap;
    observatory.setReferenceOwned (false);
    KIRIN_OS_ACCESS_REQUIRE (! observatory.isReferenceOwned());
    auto* reference = observatory.findChildWithID ("observatory-reference");
    KIRIN_OS_ACCESS_REQUIRE (reference != nullptr && reference->isEnabled());
    observatory.setReferenceOwned (true);
    KIRIN_OS_ACCESS_REQUIRE (observatory.isReferenceOwned());
    observatory.setSize (300, 200);
    auto* note = observatory.findChildWithID ("observatory-note");
    auto* menu = observatory.findChildWithID ("observatory-menu");
    auto* stop = observatory.findChildWithID ("observatory-stop");
    KIRIN_OS_ACCESS_REQUIRE (note != nullptr && ! note->isVisible());
    KIRIN_OS_ACCESS_REQUIRE (menu != nullptr && menu->isVisible());
    KIRIN_OS_ACCESS_REQUIRE (stop != nullptr && ! stop->isVisible());
    observatory.setSize (600, 400);
    {
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        for (const auto& state : { std::pair{false, false}, std::pair{true, false}, std::pair{true, true} })
        {
            observatory.setNoteAvailability (state.first, state.second);
            KIRIN_OS_ACCESS_REQUIRE (! note->isVisible()); // retired: never shown, so it has no unavailable state to explain
            KIRIN_OS_ACCESS_REQUIRE (note->getTitle().isEmpty() && note->getDescription().isEmpty());
        }
    }
    for (bool owned : { false, true })
    {
        observatory.setReferenceOwned (owned);
        for (bool recording : { false, true, false })
        {
            observatory.setRecordActive (recording);
            observatory.setNoteAvailability (owned, recording);
            KIRIN_OS_ACCESS_REQUIRE (! note->isVisible());
        }
    }
    observatory.setRecordActive (true);
    KIRIN_OS_ACCESS_REQUIRE (stop->isVisible());
    observatory.setRecordActive (false);
    KIRIN_OS_ACCESS_REQUIRE (! stop->isVisible());
}
}
