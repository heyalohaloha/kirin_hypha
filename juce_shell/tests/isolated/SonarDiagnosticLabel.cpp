#include "../../src/signal/AdmissionObservationStages.h"
#include "../../src/signal/SonarDiagnosticLabel.h"
#include <string_view>
using hypha::signal_product::sonarDiagnosticLabel;
using namespace std::literals;
static_assert (sonarDiagnosticLabel (2, "sonar") == "Cakewalk Sonar"sv);
static_assert (sonarDiagnosticLabel (2, "sonar.exe") == "Cakewalk Sonar"sv);
static_assert (sonarDiagnosticLabel (2, "cakewalk") == "Cakewalk"sv);
static_assert (sonarDiagnosticLabel (2, "cakewalk.exe") == "Cakewalk"sv);
static_assert (sonarDiagnosticLabel (3, "sonar") == "Other"sv);
static_assert (sonarDiagnosticLabel (1, "cakewalk.exe") == "Other"sv);
static_assert (sonarDiagnosticLabel (2, "sonar-helper.exe") == "Other"sv);
static_assert (sonarDiagnosticLabel (2, "folder/sonar.exe") == "Other"sv);
static_assert (sonarDiagnosticLabel (2, "cakewalk studio") == "Other"sv);
int main()
{
    using namespace hypha::signal_product;
    AdmissionObservationStages<unsigned> check;
    const auto absent = sonarStoppedObservationStage ("BLOCKED SONAR NO RECENT PROCESSING");
    const auto recentButUnqualified = sonarStoppedObservationStage ("BLOCKED SONAR DEVICE BUFFER");
    return check.first (1, true, absent) && ! check.first (1, true, absent)
        && check.first (1, true, recentButUnqualified) && ! check.first (1, true, recentButUnqualified)
        && ! check.first (1, false, recentButUnqualified) && check.first (2, true, absent)
        ? 0 : 1;
}

using namespace hypha::signal_product;
static_assert (sonarStoppedObservationStage ("BLOCKED SONAR NO RECENT PROCESSING") == 2);
static_assert (sonarStoppedObservationStage ("BLOCKED SONAR DEVICE BUFFER") == 4);
static_assert (sonarStoppedObservationStage ("BLOCKED STUDIO NO RECENT PROCESSING") == 0);
