// Internal implementation fragment: included at the original scope.
enum class VisibleTrial { unverified, outside, meets };
struct PresentedNeedle
{
    int ms;      // Offset in the same independently calibrated capture clock.
    unsigned presentId;
    int column;  // Measured needle coordinate, not a predicted/interpolated input.
    unsigned instanceEpoch = 0; // A physical window containing the exact PRE/POST instance.
    unsigned viewGeometryEpoch = 0; // One monitor / scale / needle face geometry and scope.
};
struct VisibleReceipt
{
    VisibleTrial onset = VisibleTrial::unverified, sustained = VisibleTrial::unverified;
    int firstMs = -1;
    int firstSecond = 0, secondSecond = 0;
};
VisibleReceipt scoreVisibleTrial (const std::vector<PresentedNeedle>& frames,
                                  bool sameTrialAndClock, bool completeCapture,
                                  bool sustainedVaryingStimulus, int clockErrorMs)
{
    if (! sameTrialAndClock || ! completeCapture || clockErrorMs < 0 || clockErrorMs > 50
        || frames.empty() || frames.front().ms >= 0 || frames.front().presentId == 0
        || frames.front().instanceEpoch == 0 || frames.front().viewGeometryEpoch == 0)
        return {};
    const auto instance = frames.front().instanceEpoch;
    const auto geometry = frames.front().viewGeometryEpoch;
    int last = frames.front().ms, column = frames.front().column;
    unsigned present = frames.front().presentId;
    VisibleReceipt result;
    for (std::size_t k = 1; k < frames.size(); ++k)
    {
        const auto& f = frames[k];
        if (f.ms <= last || f.presentId <= present
            || f.instanceEpoch != instance || f.viewGeometryEpoch != geometry)
            return {}; // Never count a scale/window/instance jump as actual needle movement.
        last = f.ms; present = f.presentId;
        if (f.ms < 0) { column = f.column; continue; }
        if (f.column == column) continue;
        column = f.column;
        if (result.firstMs < 0) result.firstMs = f.ms;
        else if (f.ms - result.firstMs <= 1000) ++result.firstSecond;
        else if (f.ms - result.firstMs <= 2000) ++result.secondSecond;
    }
    if (result.firstMs < 0)
    {
        if (last >= 100 + clockErrorMs) result.onset = VisibleTrial::outside;
        return result; // no rate can be inferred without an observed response
    }
    const auto first = result.firstMs;
    if (first - clockErrorMs > 100) result.onset = VisibleTrial::outside;
    else if (first + clockErrorMs <= 100) result.onset = VisibleTrial::meets;
    // Relative cadence uses one presentation clock; it does not consume the
    // audio-to-presentation origin uncertainty a second time. Need a varying
    // stimulus and two complete windows; equal positions are not new motion.
    if (sustainedVaryingStimulus && last - first >= 2000)
        result.sustained = result.firstSecond >= 30 && result.secondSecond >= 30
            ? VisibleTrial::meets : VisibleTrial::outside;
    return result;
}
void verifyVisibleReceiptCannotUseOneClockForAllSurfaces()
{
    const auto build = [] (int onset, int secondInterval) {
        std::vector<PresentedNeedle> frames { {-16, 1, 0, 1, 1} };
        const auto add = [&] (int ms, int c) { frames.push_back ({ms, unsigned (frames.size() + 1), c, 1, 1}); };
        add (onset, 1);
        for (int t = 25, i = 2; t <= 1000; t += 25, ++i) add (onset+t, i);
        for (int t = 1000+secondInterval, i = 42; t <= 2000; t += secondInterval, ++i) add (onset+t, i);
        if (frames.back().ms < onset+2000) add (onset+2000, frames.back().column);
        return frames;
    };
    const auto frames = build (15, 25);
    const auto score = [&] (const auto& trial, int uncertainty = 8) {
        return scoreVisibleTrial (trial, true, true, true, uncertainty);
    };
    const auto both = score (frames);
    require (both.onset == VisibleTrial::meets && both.sustained == VisibleTrial::meets
        && both.firstMs == 15 && both.firstSecond == 40 && both.secondSecond == 40,
        "separate initial visible movement and two full seconds of moving coordinates");
    require (scoreVisibleTrial (frames, false, true, true, 8).onset == VisibleTrial::unverified,
             "cross-device onset without calibration");
    require (scoreVisibleTrial (frames, true, false, true, 8).onset == VisibleTrial::unverified,
             "capture coverage unproved");
    require (scoreVisibleTrial (frames, true, true, false, 8).sustained == VisibleTrial::unverified,
             "no cadence judgement after the test stimulus settles");
    auto repeated = frames;
    repeated[3].presentId = repeated[2].presentId;
    require (score (repeated).onset == VisibleTrial::unverified, "one presentation cannot count twice");
    auto noTail = frames; noTail.pop_back();
    require (score (noTail).onset == VisibleTrial::meets && score (noTail).sustained == VisibleTrial::unverified,
             "missing tail does not erase the observed first motion or prove rate");
    auto stationary = frames;
    for (auto& f : stationary) f.column = 0;
    require (score (stationary).onset == VisibleTrial::outside, "repaint callbacks alone do not move a pixel");
    auto dpiswitched = frames;
    dpiswitched[1].viewGeometryEpoch = 2;
    require (score (dpiswitched).onset == VisibleTrial::unverified,
             "a DPI or monitor transfer before the first observed motion is not a new frame");
    dpiswitched = frames;
    dpiswitched.back().viewGeometryEpoch = 2;
    require (score (dpiswitched).sustained == VisibleTrial::unverified,
             "a monitor/geometry change cannot aggregate two timing cohorts");
    auto mixedInstances = frames;
    mixedInstances[2].instanceEpoch = 2;
    require (score (mixedInstances).onset == VisibleTrial::unverified,
             "changing a PRE/POST window or attributable instance requires another receipt");
    mixedInstances.front().instanceEpoch = 0;
    require (score (mixedInstances).sustained == VisibleTrial::unverified,
             "missing initial identity is not evidence of a stable source");
    require (score (build (15, 32)).sustained == VisibleTrial::meets
             && score (build (15, 34)).sustained == VisibleTrial::outside,
             "separate a real second near the 30-Hz boundary from a low-cadence second");
    const auto delayed = build (102, 25);
    require (score (delayed, 8).onset == VisibleTrial::unverified, "uncertainty crosses 100 ms");
    require (score (delayed, 1).onset == VisibleTrial::outside && score (delayed, 1).sustained == VisibleTrial::meets,
             "late first pixel does not imply low real cadence");
    require (score (build (15, 40)).sustained == VisibleTrial::outside,
             "early with a fast first second cannot hide a slow following second");
    require (score (build (100, 25), 0).onset == VisibleTrial::meets, "100 ms inclusive");
    require (score (build (101, 25), 0).onset == VisibleTrial::outside, "101 ms fails");
}
}
