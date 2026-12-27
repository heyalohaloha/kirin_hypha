#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaMeterMaterial.h"
#include "HyphaObservatoryContract.h"
#include "HyphaPresentationContext.h"
#include "HyphaVuCalibration.h"
#include "kirin_hypha_ffi.h"

namespace hypha::hybrid_vu
{
constexpr double referenceDbfs = -18.0;

struct State
{
    observatory::Role role;
    const KirinMeterSession& meter;
    const KirinWatchDisplay& watch;
    bool currentAvailable = false;
    bool cumulativeAvailable = false;
    bool watchAvailable = false;
    bool shortTermLoudness = false;
    bool recording = false;
    juce::String connectionText;
    juce::Colour connectionColour;
    bool jungle = false;
    presentation::Context presentation = presentation::defaultContext();
    int calibrationDbfs = vu_calibration::defaultDbfs;
    bool drawNeedles = true;
    meter_material::Material material = meter_material::Material::glass;
    const KirinMeterSession* heldNumbers = nullptr;
    const KirinWatchDisplay* heldWatchNumbers = nullptr;
};

float vuNormalized (double dbfs, int calibrationDbfs = vu_calibration::defaultDbfs) noexcept;
// The stored signal and calibration are common; only the dial's transfer curve differs.
float needleNormalized (double dbfs, int calibrationDbfs, meter_material::Material) noexcept;
juce::RectangleList<int> needleDirtyRegions (juce::Rectangle<int>, int channel, float before, float after,
                                           meter_material::Material);
void paintNeedles (juce::Graphics&, juce::Rectangle<int>, const State&, float left, float right);
float truePeakNormalized (double dbtp) noexcept;
void paint (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintStatic (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintDynamic (juce::Graphics&, juce::Rectangle<int>, const State&);
// Explicit VU-only layers. Existing LU/metric callers use the unchanged helpers above.
void paintVuStatic (juce::Graphics&, juce::Rectangle<int>, const State&);
// Ivory per-window base: field and immutable dials are composited on the native surface once.
void paintIvoryWindowStatic (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintVuDynamic (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintIvoryPeakLabels (juce::Graphics&, juce::Rectangle<int>, const State&);
void paintDialLayer (juce::Graphics&, juce::Rectangle<int>, const State&, bool captions);
}
