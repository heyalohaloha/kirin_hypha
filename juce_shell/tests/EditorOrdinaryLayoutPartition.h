#pragma once
#include "EditorResizeGripCheck.h"
#include <cstdlib>
#include <optional>

namespace hypha::tests::editor_product::ordinary_layout
{
inline std::optional<int> runPartition (std::string_view option)
{
    constexpr std::string_view prefix = "--ordinary-editor-";
    if (option.substr (0, prefix.size()) != prefix) return std::nullopt;
    option.remove_prefix (prefix.size());
    if (const auto* slice = find (option))
        verifyLanguageSwitch (*slice);
    else if (option == "resize")
    {
        verifyMagnifiedEditor();
        verifyResizeGrip();
    }
    else return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
}
