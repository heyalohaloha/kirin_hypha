#pragma once

#include "HyphaMeterMaterial.h"
#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::meter_material
{
inline constexpr int glassAction = 32, ivoryAction = 33;

inline void addMenu (juce::PopupMenu& parent, Material selected)
{
    juce::PopupMenu finishes;
    finishes.addItem (glassAction, "Glass (Hypha)", true, selected == Material::glass);
    finishes.addItem (ivoryAction, "Ivory (Kirin OS)", true, selected == Material::ivory);
    parent.addSubMenu ("Meter finish", finishes);
}

inline std::optional<Material> menuChoice (int result) noexcept
{
    if (result == glassAction) return Material::glass;
    if (result == ivoryAction) return Material::ivory;
    return std::nullopt;
}
}
