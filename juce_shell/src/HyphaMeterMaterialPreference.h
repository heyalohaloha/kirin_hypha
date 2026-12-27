#pragma once

#include "HyphaMeterMaterial.h"
#include <juce_core/juce_core.h>

namespace hypha
{
class MeterMaterialPreference final
{
public:
    explicit MeterMaterialPreference (juce::File storageFile);
    static MeterMaterialPreference& shared();

    meter_material::Material material();
    bool setMaterial (meter_material::Material);
    // The explicit clock overloads exercise the cross-window read interval without sleeping.
    meter_material::Material materialAt (juce::uint32 now);
    bool setMaterialAt (meter_material::Material, juce::uint32 now);

private:
    juce::File file;
    juce::CriticalSection stateLock;
    meter_material::Material cached = meter_material::Material::glass;
    bool haveRead = false, sessionOverride = false;
    juce::uint32 lastRefreshMs = 0u;
};

}
