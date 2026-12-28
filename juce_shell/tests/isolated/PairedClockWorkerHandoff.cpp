#include "u07q/Clock.h"
#include <cassert>
#include <future>
#include <thread>

using namespace hypha;
using namespace hypha::u07q;

static HostProcessClock at (Word frame)
{
    HostProcessClock o;
    o.hasPosition = true;
    o.positionSamples = 704; // stopped project position is unrelated to native frame
    o.auxiliary = { static_cast<std::int64_t> (frame), AuxiliaryClockSource::vst3Continuous, true };
    return o;
}

int main()
{
    constexpr Word frames = 480;
    constexpr Format format { 2, 48000, frames, 2, 2, 64 };
    const auto caller = std::this_thread::get_id();
    const auto elsewhere = [&] (PairedClock& pair, bool post, HostProcessClock f)
    {
        return std::async (std::launch::async, [&, post, f]
        {
            assert (std::this_thread::get_id() != caller);
            return pair.observe (post, f, format);
        }).get();
    };

    PairedClock valid;
    for (Word i = 0; i != 12; ++i)
    {
        const auto start = i * frames;
        if ((i & 1u) == 0)
        {
            assert (valid.observe (false, at (start), format));
            assert (elsewhere (valid, true, at (start)));
        }
        else
        {
            assert (elsewhere (valid, false, at (start)));
            assert (valid.observe (true, at (start), format));
        }
        assert (valid.closed.load() == start + frames && ! valid.fault.load());
    }

    PairedClock wrongFrame;
    assert (wrongFrame.observe (false, at (0), format));
    assert (! elsewhere (wrongFrame, true, at (1)) && wrongFrame.fault.load());
    assert (! elsewhere (wrongFrame, true, at (0))); // can't recover old lineage

    PairedClock missing;
    assert (missing.observe (false, at (0), format));
    assert (! elsewhere (missing, false, at (frames)) && missing.fault.load());

    PairedClock duplicate;
    assert (duplicate.observe (false, at (0), format));
    assert (elsewhere (duplicate, true, at (0)));
    assert (! elsewhere (duplicate, true, at (0)) && duplicate.fault.load());

    PairedClock gap;
    assert (gap.observe (false, at (0), format));
    assert (elsewhere (gap, true, at (0)));
    assert (! elsewhere (gap, false, at (frames + 288)) && gap.fault.load());

    PairedClock noNative;
    auto unproven = at (0);
    unproven.auxiliary.valid = false; // B73 legacy source cannot substitute the project/native clocks
    assert (! elsewhere (noNative, false, unproven) && noNative.fault.load());
}
