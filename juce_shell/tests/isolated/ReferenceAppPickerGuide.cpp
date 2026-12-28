#include "../ReferenceAppPickerGuideFixture.h"

#include <cstdlib>
#include <iostream>

int main()
{
    unsigned tests = 0;
    hypha::tests::app_picker_guide_contract::snapshots ([&] (bool ok, const char* message) {
        if (!ok) { std::cerr << message << '\n'; std::exit (1); }
        ++tests;
    });
    std::cout << "N1633 ordinary picker snapshots: " << tests << '/' << tests << '\n';
}
