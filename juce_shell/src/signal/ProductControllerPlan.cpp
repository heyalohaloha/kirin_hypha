#include "../PluginProcessor.h"
#include "ProductSignalApi.h"
#include "ProductPlanWrapper.h"
#include "ProductStoppedPlanEntryV2.h"
#include <cmath>
#include <cstdint>

namespace hypha::signal_product::controller_plan
{
using Selection = hypha::measure_face::SignalSelection;
using Wave = hypha::measure_face::Wave;
Selection offeredPlan (const hypha::signal_product::HostEvidence& host, bool level)
{
    Selection out;
    const auto* label = sessionWrapper (host.wrapper);
    if (! label) return {};
    out.host = juce::String::fromUTF8 (host.executable);
    out.format = label;
    out.plan = level ? 2 : 1;
    out.locked = false;
    out.buffer = host.buffer;
    out.sampleRate = host.rate;
    out.measuredChannels = static_cast<std::uint8_t> (host.channels);
    out.repeats = level ? 1 : 3;
    out.family = level ? "LEVEL" : "LEVEL x FREQ";
    const auto frames = level ? 10u * ((host.rate + 5u) / 10u) : host.rate;
    out.segments.push_back ({ Wave::sine, 1000., 0., -18., frames, 1, "L/R" });
    return out;
}
bool describe (const Selection& plan, const hypha::signal_product::HostEvidence& host,
               hypha::signal_product::RunSpec& request, const char*& reason)
{
    const auto* label = sessionWrapper (host.wrapper);
    if (plan.passive())
    { reason = "BLOCKED PLAN LISTEN ONLY"; return false; }
    if (! label || ! plan.usable() || plan.segments.size() != 1 || plan.focus || plan.calibration)
        return false;
    if (plan.sampleRate != host.rate || ! sameConfiguredPlan (plan.buffer, host.buffer)
        || plan.host != juce::String::fromUTF8 (host.executable) || plan.format != label)
    { reason = "BLOCKED PLAN FORMAT CHANGED"; return false; }
    const auto& part = plan.segments.front();
    if (plan.locked && ! plan.edited && plan.origin.valid() && plan.recipeCode >= 11)
    {
        if (part.frames > UINT32_MAX || ! std::isfinite (part.hz)
            || part.peakDbfs < -120. || part.peakDbfs > 0. || ! std::isfinite (part.peakDbfs)) return false;
        request.plan = plan.plan;
        request.program = { plan.plan, part.seed, part.hz, part.peakDbfs, static_cast<std::uint32_t> (part.frames),
                            plan.repeats, 0, plan.recipeCode, plan.programDigest };
        const double ceiling = part.peakDbfs * 100. + (plan.recipeCode == 16 ? 0.5 : 0.);
        request.peakCentidB = static_cast<std::int16_t> (juce::jlimit (-6000., 0., std::ceil (ceiling)));
        return true;
    }
    if (part.channel != "L/R" || part.frames > UINT32_MAX || part.endHz != 0.
        || (part.wave != Wave::sine && part.wave != Wave::pink)
        || part.peakDbfs < -60. || part.peakDbfs > 0. || ! std::isfinite (part.peakDbfs)) return false;
    const auto purpose = plan.family == "LEVEL x FREQ" ? 1u : (plan.family == "LEVEL" ? 2u : 0u);
    if (! purpose || ! host.rate || ! part.frames || part.frames > host.rate * 6u || ! std::isfinite (part.hz)) return false;
    if (purpose == 1u)
    {
        const auto cycles = part.hz * double (part.frames) / host.rate;
        if (part.wave != Wave::sine || plan.repeats != 3 || part.hz >= host.rate * 0.45) return false;
        if (cycles < 1. || std::abs (cycles - std::round (cycles)) > 1e-9)
        { reason = "BLOCKED PLAN INCOMPLETE SINE CYCLE"; return false; }
    }
    else
    {
        const auto quantum = (host.rate + 5u) / 10u;
        if (! quantum || plan.repeats != 1
            || (part.wave == Wave::pink ? part.hz != 0. : (part.hz <= 0. || part.hz > host.rate * 0.45))) return false;
        if (part.frames < quantum * 4u || part.frames % quantum)
        { reason = "BLOCKED PLAN LEVEL DURATION GRID"; return false; }
    }
    request.plan = plan.plan;
    request.program = { plan.plan, part.seed, part.hz, part.peakDbfs, static_cast<std::uint32_t> (part.frames),
                        plan.repeats, part.wave == Wave::sine ? 1u : 2u, purpose };
    request.peakCentidB = static_cast<std::int16_t> (std::ceil (part.peakDbfs * 100.));
    return true;
}
}
