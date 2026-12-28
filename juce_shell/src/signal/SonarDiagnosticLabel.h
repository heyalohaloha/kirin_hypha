#pragma once
#include <string_view>
namespace hypha::signal_product {
// Lowercase native basename. Bounded diagnostic label only (no raw path, project
// or account string). Never used for device evidence, pair selection, or Start.
inline constexpr const char* sonarDiagnosticLabel (unsigned wrapper, std::string_view lower) noexcept
{
    if (wrapper != 2) return "Other";
    if (lower == "sonar" || lower == "sonar.exe" || lower == "cakewalk sonar"
        || lower == "cakewalk sonar.exe") return "Cakewalk Sonar";
    if (lower == "cakewalk" || lower == "cakewalk.exe") return "Cakewalk";
    return "Other";
}
}
