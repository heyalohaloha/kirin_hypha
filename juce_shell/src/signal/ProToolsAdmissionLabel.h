#pragma once
#include <string_view>
namespace hypha::signal_product {
// Called with the existing lower-case executable basename. This only labels diagnostics;
// neither AAX session admission nor stopped-buffer checks depend on this label.
inline constexpr bool proToolsAaxDiagnostic (unsigned wrapper, std::string_view lower) noexcept
{
    return wrapper == 3 && (lower == "pro tools" || lower == "protools");
}
}
