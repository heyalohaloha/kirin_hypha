// Included by VuNeedleMotionTest.cpp: Record range whole callback motion tests.
void verifyRecordWindowPublicationPolicy()
{
    for (int rate : { 44100, 48000, 96000 })
        for (int frames : { 512, 1024, 2048 })
        {
            const bool slow = frames * 30 > rate;
            require (wantsWholeCallbackSlices (false, 0, frames, frames, true, true, true, rate) == slow,
                     "only a long intact recording callback adds watch observations");
            require (wantsWholeCallbackSlices (false, 0, frames, frames, false, true, true, rate),
                     "ordinary watch policy is unchanged");
            for (const bool rec : { false, true }) {
                require (!wantsWholeCallbackSlices (false, 1, frames, frames, rec, true, true, rate), "start clipped");
                require (!wantsWholeCallbackSlices (false, 0, frames-1, frames, rec, true, true, rate), "end clipped");
                require (!wantsWholeCallbackSlices (true, 0, frames, frames, rec, true, true, rate), "new epoch");
            }
            require (!wantsWholeCallbackSlices(false,0,frames,frames,true,false,true,rate), "stopped record");
            require (!wantsWholeCallbackSlices(false,0,frames,frames,true,true,false,rate), "uncertified position");
            LiveTap tap; tap.prepare (rate, frames);
            std::vector<float> input (static_cast<std::size_t> (frames)*2, .2f);
            unsigned realPoints=0;
            tap.pushWithSlices(input.data(),frames,2,true,true,0,1000000000,true,slow,
                [&](const LiveReading& r) noexcept { if (r.feeding && r.coherent) ++realPoints; });
            const auto final=tap.reading();
            require (final.coherent && final.feeding && final.aheadSeconds < .1, "same callback terminal reference");
            require ((realPoints+1)*static_cast<double>(rate)/frames>=30.0,
                     "whole-record point capacity; not a disk delivery or OS paint frequency");
        }
}
