#include "../src/SurroundProductAdmission.h"
#include <cstdlib>

namespace
{
using namespace kirin::surround_product_admission;
void require (bool value) { if (! value) std::abort(); }

Layouts forPair (const Set& input, const Set& output)
{
    Layouts value;
    value.inputBuses.add (input);
    value.outputBuses.add (output);
    return value;
}
}

int main()
{
    const auto mono = Set::mono(), stereo = Set::stereo(), surround = Set::create5point1();
    require (supports (forPair (mono, mono)));
    require (supports (forPair (stereo, stereo)));
    require (! supports (forPair (mono, stereo)));
    require (! supports (forPair (stereo, mono)));
    require (! supports (Layouts {}));
    auto inputOnly = forPair (mono, mono);
    inputOnly.outputBuses.clear();
    require (! supports (inputOnly));
    auto outputOnly = forPair (stereo, stereo);
    outputOnly.inputBuses.clear();
    require (! supports (outputOnly));
    require (! supports (forPair (Set::disabled(), Set::disabled())));
    require (! supports (forPair (Set::discreteChannels (2), Set::discreteChannels (2))));
    require (! supports (forPair (Set::discreteChannels (6), Set::discreteChannels (6))));
    // Full Cartesian input/output matrix, not equivalent to mere channel counts.
    for (const auto& in : { Set::disabled(), mono, stereo, Set::discreteChannels (2), Set::create5point0(), surround, Set::discreteChannels (6), Set::create7point1() })
        for (const auto& out : { Set::disabled(), mono, stereo, Set::discreteChannels (2), Set::create5point0(), surround, Set::discreteChannels (6), Set::create7point1() })
            require (supportsProduction (forPair (in, out)) == (in == out && (in == mono || in == stereo)));
    const auto ambisonic = Set::ambisonic (1);
    require (! supportsProduction (forPair (ambisonic, ambisonic)));
    require (! supportsProduction (forPair (ambisonic, stereo)));
    require (! supportsProduction (forPair (mono, ambisonic)));
    const auto exact = forPair (surround, surround);
    require (! supports (exact)); // Product, no wrapper witness.
    require (! exact51SetMatchesOrderedRoles (Set::discreteChannels (6), canonical51));
    ValidationWitness evidence { canonical51, canonical51, 42, true, true };
    require (supports (exact, &evidence, 42)); // Isolated positive, not a host proof.
    require (! supports (exact, &evidence, 0));
    require (! supports (exact, &evidence, 43));
    require (! supports (forPair (surround, stereo), &evidence, 42));
    require (! supports (forPair (Set::create5point0(), Set::create5point0()), &evidence, 42));
    require (! supports (forPair (Set::create7point1(), Set::create7point1()), &evidence, 42));
    auto wrongOutput = evidence;
    wrongOutput.actualOutputRoles[1] = KIRIN_CHANNEL_ROLE_CENTRE;
    wrongOutput.actualOutputRoles[2] = KIRIN_CHANNEL_ROLE_RIGHT;
    require (! supports (exact, &wrongOutput, 42));
    auto missingIngress = evidence;
    missingIngress.preciseMeasurementIngress = false;
    require (! supports (exact, &missingIngress, 42));
    auto missingExclusions = evidence;
    missingExclusions.measurementOnlyExclusionsReady = false;
    require (! supports (exact, &missingExclusions, 42));
}
