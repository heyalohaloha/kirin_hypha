#include "HyphaMeterMaterialPreference.h"
#include "HyphaUiPreferences.h"
#include <utility>

namespace hypha
{
namespace
{
constexpr auto key = "meter_material";
// The editor updates at its own presentation rate; leave one tick inside a second.
constexpr juce::uint32 refreshIntervalMs = 900u;
}

MeterMaterialPreference::MeterMaterialPreference (juce::File storageFile)
    : file (std::move (storageFile)) {}

MeterMaterialPreference& MeterMaterialPreference::shared()
{
    static MeterMaterialPreference preference (ui_preferences::defaultFile());
    return preference;
}

meter_material::Material MeterMaterialPreference::material()
{
    return materialAt (juce::Time::getApproximateMillisecondCounter());
}

meter_material::Material MeterMaterialPreference::materialAt (juce::uint32 now)
{
    const juce::ScopedLock lock (stateLock);
    if (! sessionOverride && (! haveRead || now - lastRefreshMs >= refreshIntervalMs))
    {
        cached = ui_preferences::read (file, key) == "ivory"
            ? meter_material::Material::ivory : meter_material::Material::glass;
        haveRead = true;
        lastRefreshMs = now;
    }
    return cached;
}

bool MeterMaterialPreference::setMaterial (meter_material::Material next)
{
    return setMaterialAt (next, juce::Time::getApproximateMillisecondCounter());
}

bool MeterMaterialPreference::setMaterialAt (meter_material::Material next, juce::uint32 now)
{
    using meter_material::Material;
    const juce::ScopedLock lock (stateLock);
    cached = next == Material::ivory ? Material::ivory : Material::glass;
    haveRead = true;
    lastRefreshMs = now;
    const bool persisted = ui_preferences::write (file, key, cached == Material::ivory ? "ivory" : "glass");
    sessionOverride = ! persisted;
    return persisted;
}

}
