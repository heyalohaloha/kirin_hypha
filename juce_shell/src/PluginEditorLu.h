#pragma once

#include "HyphaLuReferenceFacts.h"
#include "HyphaObservatoryView.h"
#include "PluginProcessor.h"
#include "PluginEditorMetric.h"

// The editor's part of the VU's LU face: the saved choice, and what Reference gives the face.
// POST reads its own Reference and shares the 0 with the PRE of its chain; PRE reads that copy.
namespace hypha::lu_editor
{
inline void syncChoice (observatory::View& view, KirinHyphaProcessorBase& processor)
{
    const auto packed = processor.luChoicePreference();
    view.lu().restore (lu_needle::packedLuFace (packed), lu_needle::packedWindow (packed));
    view.setMetricFace (processor.metricFacePreference());
}

inline void configure (observatory::View& view, KirinHyphaProcessorBase& processor)
{
    syncChoice (view, processor);
    view.onMetricFaceChoice = [&processor] (metric_needle::Face face) { processor.setMetricFacePreference (face); };
    view.lu().onChoice = [&processor] (bool luFace, lu_needle::Window window)
    { processor.setLuChoicePreference (lu_needle::packChoice (luFace, window)); };
}

inline metric_needle::Frame refreshPost (observatory::View& view, KirinHyphaProcessorBase& processor,
                         const reference_audition::Snapshot& runtime, int observedPairState)
{
    syncChoice (view, processor);
    // The same condition that lets B and C list Kirin OS's sets.
    const bool readable = processor.stereoWorkflowsSupported() && processor.licenseIsOs() && runtime.libraryReceived;
    auto facts = lu_needle::referenceFacts (runtime, readable, view.lu().window());
    facts.entitled = processor.licenseIsOs();
    view.lu().setFacts (facts);
    const auto face = processor.metricFacePreference();
    processor.setReferenceMetricObservationEnabled (readable && metric_needle::metric (face));
    auto needle = metric_editor::facts (processor, runtime, face, observedPairState);
    view.setMetricFrame (needle);
    return needle;
}

inline metric_needle::Frame refreshPre (observatory::View& view, KirinHyphaProcessorBase& processor)
{
    syncChoice (view, processor);
    const auto face = processor.metricFacePreference();
    processor.setPreSharpObservationEnabled (view.isShowing() && view.metricFaceActive()
        && face == metric_needle::Face::sharp && processor.isPlaying());
    auto shared = processor.sharedLuZero();
    const bool readable = shared.readable && processor.stereoWorkflowsSupported() && processor.licenseIsOs();
    // The library being readable is distinct from having selected a song.
    shared.readable = readable;
    shared.entitled = processor.licenseIsOs();
    view.lu().setFacts (shared);
    processor.setReferenceMetricObservationEnabled (readable && view.isShowing()
        && (face == metric_needle::Face::psr || face == metric_needle::Face::crest));
    auto needle = metric_editor::preFacts (processor, face, readable);
    view.setMetricFrame (needle);
    return needle;
}
}
