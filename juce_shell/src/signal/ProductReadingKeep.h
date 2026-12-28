#pragma once
#include "ProductMeasurementSeries.h"
#include "ProductToneGroup.h"
// What "View results" keeps of a SIGNAL reading that leaves its branch early (sky45 6).
namespace hypha::signal_product
{
// The receipt's words stay with it, whichever branch returns. Guidance that was
// already on screen is not an answer, so only words written after it count.
struct ReceiptWords
{
    measure_face::SignalSnapshot& signal;
    const juce::String before { signal.status };
    ~ReceiptWords() { if (signal.standaloneReceipt != 0 && signal.status != before) signal.receiptWords = signal.status; }
};
// HARMONICS (and its missing control): the answer, and the orders it was read from.
inline void keepTone (measure_face::AutoSnapshot& result, measure_face::SignalSnapshot& signal,
                      const NativeResult& point, const measure_face::SignalSelection& plan, std::uint64_t revision,
                      bool (*same) (const measure_face::SignalSelection&, const measure_face::SignalSelection&))
{
    result.stage = point.kind == 31 ? measure_face::SessionStage::stopped : measure_face::SessionStage::complete;
    result.status = signal.status = toneLabel (point);
    result.revision = revision;
    signal.results.clear();
    const auto* old = result.lookup (plan.origin);
    if (point.kind != 27 || signal.standaloneReceipt != point.receipt || ! point.receipt || ! old
        || old->trial == point.receipt || ! same (old->selection, plan) || ! same (signal.selection, plan)) return;
    auto heard = *old;
    heard.trial = point.receipt; heard.delta = point.value; heard.low = point.low; heard.high = point.high;
    heard.measured = true; heard.varying = false; heard.coherent = point.qualifier == 1;
    heard.levelFocus = point.qualifier;
    heard.spectrum.assign (point.curve.begin(), point.curve.end());
    measured::harmonicSeries (result, signal, heard);
}
}
