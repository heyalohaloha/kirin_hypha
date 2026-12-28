#pragma once
// Included by VuNeedleMotionTest.cpp inside its anonymous namespace.
void verifySineAndBlocks()
{
    for (int rate : { 44100, 48000, 88200, 96000, 176400, 192000 })
    {
        LiveTap tap; tap.prepare (rate, 2048); tap.setEnabled (true);
        double oldSum = 0;
        RectifierOracle oracle (rate);
        const int frames = rate * 2, window = static_cast<int> (std::lround (rate * .3));
        std::vector<float> input (static_cast<size_t> (frames) * 2);
        for (int frame = 0; frame < frames; ++frame)
        {
            const auto v = static_cast<float> (.1 * std::sin (2 * 3.14159265358979323846 * 1000 * frame / rate));
            input[(size_t) frame * 2] = v; input[(size_t) frame * 2 + 1] = v * .5f;
            const auto rectified = oracle.push (v);
            if (frame >= frames - window) oldSum += rectified;
        }
        int at = 0, block = 0;
        while (at < frames)
        {
            const auto count = std::min (block++ % 2 == 0 ? 2048 : 63, frames - at);
            tap.push (input.data() + at * 2, count, 2); at += count;
        }
        const auto legacy = 20 * std::log10 (oldSum / window * 1.5707963267948966);
        require (std::abs (tap.level (0) - legacy) < 0.0002, "steady sine matches the old full-wave mean calibration");
        require (std::abs (tap.level (1) - tap.level (0) + 6.020599913) < 1.0e-7, "channels stay independent");
        LiveTap singles; singles.prepare (rate, 1); singles.setEnabled (true);
        for (int frame = 0; frame < frames; ++frame) singles.push (input.data() + frame * 2, 1, 2);
        require (singles.reading().needles[0].value == tap.reading().needles[0].value,
                 "callback size cannot change a bit of the response");
        std::cout << rate << " Hz steady: old=" << legacy << " new=" << tap.level (0) << " dBFS\n";
    }
}
