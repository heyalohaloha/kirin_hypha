#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaShortcutBindings.h"
#include "../src/HyphaSurfacePresentation.h"
#include <string_view>

using hypha::observatory::Domain;
using hypha::observatory::Role;
using hypha::measure_face::Mode;
using hypha::surface_presentation::measurementDomains;
using hypha::surface_presentation::measurementLabels;

static_assert (measurementDomains.size() == 5 && measurementLabels.size() == 5);
static_assert (measurementDomains[3] == Domain::space && measurementDomains[4] == Domain::measure);
static_assert (std::string_view { measurementLabels[4] } == "MEASURE");
static_assert (! hypha::observatory::domainCapabilities (Role::pre).allows (Domain::measure));
static_assert (hypha::observatory::domainCapabilities (Role::post).allows (Domain::measure));
static_assert (hypha::measure_face::selectedMode (false, false) == Mode::automatic);
static_assert (hypha::measure_face::selectedMode (true, false) == Mode::sound);
static_assert (hypha::measure_face::selectedMode (false, true) == Mode::signal);

int main()
{
    using namespace hypha::shortcuts;
    for (const auto& binding : table::bindings)
        if (binding.command == Command::showMeasure)
            return binding.key == '5' && ! binding.shift && binding.postOnly ? 0 : 1;
    return 1;
}
