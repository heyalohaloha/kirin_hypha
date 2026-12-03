#include "W5LinearProductFixture.h"
#include <iostream>

int main (int argc, char** argv)
try
{
    ReferenceValidationStorageSandbox delegated;
    hypha::pre_display::Controller::placeUnderForTest (delegated.directory());
    juce::ScopedJuceInitialiser_GUI initialise;
    using namespace w5_linear_product_fixture;
    require (argc == 2, "one explicit W5 acceptance case");
    const juce::String scenario (argv[1]);
    if (scenario == "480_gain_delta") w5_reaper_linear_480_gain_delta();
    else if (scenario == "seek_drops_window") w5_reaper_linear_seek_drops_window();
    else if (scenario == "pdc_change_drops_window") w5_reaper_linear_pdc_change_drops_window();
    else throw std::runtime_error ("unknown W5 acceptance case");
    std::cout << "ordinary REAPER LEVEL W5 " << argv[1] << " PASS\n";
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
