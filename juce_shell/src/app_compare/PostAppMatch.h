#pragma once

#include "AppCompareRefMeasurement.h"
#include "AppCompareRefOutput.h"
#include <chrono>
#include <vector>

namespace hypha::app_compare
{
// Serialized on the product worker, never constructed or run on the audio thread.
// The first match is measured before the App is heard. From then on a match always stands: a press measures the next
// one behind it, and between presses both sides go on being listened to, so that a quiet opening does not leave the
// rest of the song too loud. No unity fallback and no gain on ordinary A.
class PostAppMatch final
{
public:
    using Clock = std::chrono::steady_clock;
    // Keep legacy owner cases source-compatible. Silence and waiting no longer expire.
    enum class Result { pending, matched, insufficientHeadroom, noSignal, expired, failed };

    explicit PostAppMatch(std::uint64_t generation, Clock::time_point)
        : epoch(generation)
    {
        a.reset(epoch);
        e.reset(epoch);
    }

    ~PostAppMatch() { clearTick(); }

    // matched: a match stands, whatever is measured beside it. pending and failed are about the first one only.
    Result service(RefOutput& route, Clock::time_point now)
    {
        auto* queue = route.matchInput(epoch);
        if (! queue) return Result::failed;
        // A DAW request before the first publication invalidates the entire pending window.
        // Never measure a stale pair across that interruption.
        if (route.mustRestartMatch())
        {
            if (! route.discardInterruptedPairs()) return Result::pending;
            startOver();
            step = Step::measuring;
            press = 0;
        }
        if (step != Step::beside && press != 0 && ! pressIsOpen(route)) goBeside(); // cancelled, or pressed again
        // A pause of the App may pass unseen, all of it or in part: the page was left, or the capture stood still. No
        // interval reaches across such a gap, so what was heard before it never counts as heard after it.
        if ((press != 0 || step == Step::beside) && now - seenAt >= std::chrono::milliseconds(200))
        {
            queue->consume([](const PostAppMatchQueue::Block&) {});
            clearTick();
            seenAt = now;
        }
        if (step == Step::measuring && appTicks != 0 && now - appHeardAt >= std::chrono::milliseconds(100 * appPauseTicks))
        { forgetApp(); route.noteMatchTick(true, false, shown(dawTicks), 0, press); }
        if (step != Step::beside && (! route.wantsMatchInput() || route.matchViewHidden())) return standing();
        queue->consume([this, &route, queue, now](const PostAppMatchQueue::Block& block) {
            seenAt = now;
            // The pairs say which press they were kept for, whenever this worker learns of it. The first one of a press
            // starts its measurement over, so nothing from before that press, or from an earlier one, is part of it.
            if (block.press != 0 && block.press != press)
            {
                press = block.press;
                step = Step::waiting;
                startOver();
            }
            if (failed || block.press != (step == Step::beside ? 0u : press)) return;
            if ((block.rate != 44100 && block.rate != 48000 && block.rate != 96000)
                || block.channels < 1 || block.channels > 2
                || (rate && (rate != block.rate || channels != block.channels)))
            { giveUp(route); return; }
            if (! rate)
            {
                rate = block.rate;
                channels = block.channels;
                da.resize(static_cast<std::size_t>(rate / 10 * channels));
                app.resize(da.size());
                weighting.configure(rate);
            }
            const int tick = rate / 10;
            for (int pos = 0; pos < block.frames && ! failed;)
            {
                const auto count = std::min(tick - filled, block.frames - pos);
                std::copy_n(block.a.data() + pos * channels, count * channels, da.data() + filled * channels);
                std::copy_n(block.e.data() + pos * channels, count * channels, app.data() + filled * channels);
                filled += count;
                pos += count;
                if (filled != tick) continue;
                finishTick(route, *queue, now);
                if (std::exchange(restIsOld, false)) break; // begun again: the rest of this block is from before the gap
            }
        });
        if (step != Step::beside && press != 0 && ! pressIsOpen(route)) goBeside(); // cancelled before this worker first saw it
        if (! route.productFrameAccepted(epoch)) return Result::failed;
        // This worker was held up for longer than the queue lasts. What comes next does not follow what was measured:
        // the first match begins again instead of ending the comparison.
        if (press == 0 && step == Step::measuring && queue->takeOverflow()) measureAgain(route);
        return failed ? Result::failed : standing();
    }

private:
    // measuring: for the first match (press 0) or for a press. waiting: a press that has no DAW interval yet.
    // beside: a match stands and nobody waits for the next one.
    enum class Step { measuring, waiting, beside };
    static constexpr unsigned newPassageTicks = 10; // 1 s: a stop, the next song, another place in the song
    static constexpr unsigned appPauseTicks = newPassageTicks; // long enough to have changed the App's volume
    static constexpr double loudestAboveSongLu = 5.0; // the latest ten seconds never play further above the match than this

    Result standing() const noexcept { return press == 0 && step == Step::measuring ? Result::pending : Result::matched; }
    static unsigned shown(unsigned ticks) noexcept { return std::min(ticks, matchWindowTicks); }
    bool pressIsOpen(const RefOutput& route) const noexcept
    { const auto turn = route.rematchTurn(epoch); return turn.press == press && (turn.waiting() || turn.measuring()); }
    void goBeside() { startOver(); step = Step::beside; }
    // Input that cannot be measured. The first match ends here; a match that stands goes on playing.
    void giveUp(RefOutput& route)
    {
        if (press == 0 && step == Step::measuring) { clearTick(); failed = true; return; }
        (void) route.cancelWaitingMatch(epoch);
        rate = channels = 0;
        goBeside();
    }

    // Both sides of one complete 100 ms transport block, counted once each.
    // A silence flag is not permission to invent a missing block.
    void finishTick(RefOutput& route, PostAppMatchQueue& queue, Clock::time_point now)
    {
        const bool hasA = audible(da.data()), hasE = audible(app.data());
        if (step == Step::waiting)
        {
            // Until the DAW counts, nothing is measured: what the App played over a silent DAW may be
            // from before its volume was changed, and would match that level again.
            if (! hasA) { clearTick(); route.noteWaitingTick(press, hasA, hasE); return; }
            if (! route.commitRematch(epoch, press)) { goBeside(); return; }
            step = Step::measuring;
            appHeardAt = now;
        }
        if (hasE) appHeardAt = now;
        // A side that is ready first goes on with its latest ten seconds while its peer catches up:
        // its volume may be changed meanwhile, and the match is made with the level it has then.
        const bool fed = feed(a, da.data(), hasA, dawTicks) && feed(e, app.data(), hasE, appTicks);
        clearTick();
        if (! fed) { giveUp(route); return; }
        quietDawTicks = hasA ? 0 : std::min(quietDawTicks + 1, appPauseTicks);
        quietAppTicks = hasE ? 0 : std::min(quietAppTicks + 1, appPauseTicks);
        if (step == Step::beside) { listenOn(route); return; }
        // The App may be paused to change its volume, before the first match as in a rematch. After a pause, only what
        // it plays from then on is the level it has now; what it played before would be matched at a level that is gone.
        if (appTicks != 0 && quietAppTicks == appPauseTicks) forgetApp();
        route.noteMatchTick(hasA, hasE, shown(dawTicks), shown(appTicks), press);
        if (dawTicks < matchWindowTicks || appTicks < matchWindowTicks) return;
        if (! hasE) return; // it may be such a pause: decided when the App sounds again, or by the rule above
        // Sound went missing behind these pairs: the level heard now is not in them. No match is made of what is left.
        if (press == 0 && queue.takeOverflow())
        { measureAgain(route); restIsOld = true; return; }
        const auto plan = planMatch(a.facts(), e.facts(), epoch);
        if (! admissiblePlan(plan, epoch)) return;
        if (! route.publishMatch(plan, press)) { goBeside(); return; } // cancelled at the last moment
        step = Step::beside; // the ten seconds just matched are the start of what is listened to from here on
        reference = plan.reference;
        dawTicks = appTicks = matchWindowTicks;
        if (quietDawTicks >= newPassageTicks) { a.reset(epoch); dawTicks = 0; } // the DAW stopped before the App was heard
        sinceLook = 0;
    }
    // Beside a standing match. Once a second the level of all that each side has played says what the match should be.
    // It does not follow the music: a verse after a chorus stays the quieter one.
    // While the DAW is stopped its last level stands: against that the App is only ever turned down, never up.
    void listenOn(RefOutput& route)
    {
        if (quietDawTicks == newPassageTicks) { a.reset(epoch); dawTicks = 0; }
        if (quietAppTicks == newPassageTicks) { e.reset(epoch); appTicks = 0; }
        if (++sinceLook < 10 || appTicks < matchWindowTicks) return;
        sinceLook = 0;
        const bool dawNow = dawTicks >= matchWindowTicks;
        if (dawNow) reference = a.facts(dawTicks);
        auto heard = e.facts(appTicks);
        heard.lufs = std::max(heard.lufs, e.facts().lufs - loudestAboveSongLu);
        // Only while the DAW is heard: a target that rises after its last sound would be heard as the App growing alone.
        (void) route.followMatch(planMatch(reference, heard, epoch), dawNow && quietDawTicks == 0);
    }
    bool feed(RefMeasurement& meter, const float* pcm, bool present, unsigned& accepted)
    {
        if (! present) return true;
        const int tick = rate / 10;
        for (int off = 0; off < tick; off += 4096)
        {
            const auto n = std::min(4096, tick - off);
            if (! meter.push(pcm + off * channels, n, rate, channels, epoch)) return false;
        }
        accepted = std::min(accepted + 1, matchLongestTicks);
        return true;
    }
    // The App's side only.
    void forgetApp()
    {
        e.reset(epoch);
        appTicks = quietAppTicks = 0;
    }
    void startOver()
    {
        clearTick();
        a.reset(epoch);
        e.reset(epoch);
        dawTicks = appTicks = quietDawTicks = quietAppTicks = sinceLook = 0;
    }
    // The first match begins again, and what is shown of it goes back with it: neither progress nor a side that was
    // last heard before the gap may stand for the new measurement.
    void measureAgain(RefOutput& route)
    {
        startOver();
        route.noteMatchBegunAgain();
    }
    const std::uint64_t epoch;
    RefMeasurement a, e;
    MatchFacts reference {}; // the DAW's side of the match that stands
    // A pair is held on the worker only until the same 100 ms decision.
    // Independent zero-state K filters keep a loud predecessor's tail out
    // of a silent tick. Each REF meter receives its own complete audible ticks.
    reference_audition::KWeighting weighting;
    std::vector<float> da, app; // allocated once per worker, never on the render thread
    Clock::time_point seenAt {}, appHeardAt {};
    unsigned dawTicks = 0, appTicks = 0, quietDawTicks = 0, quietAppTicks = 0, sinceLook = 0; // 100 ms each
    int rate = 0, channels = 0, filled = 0;
    bool restIsOld = false;
    void clearTick() noexcept
    {
        volatile float* x = da.data();
        volatile float* y = app.data();
        for (int i = 0; i < filled * channels; ++i) { x[i] = 0; y[i] = 0; }
        filled = 0;
    }
    bool audible(const float* pcm) const noexcept
    {
        double sum = 0;
        for (int c = 0; c < channels; ++c)
        {
            reference_audition::KWeighting::State state {};
            for (int i = 0; i < filled; ++i)
            {
                const auto sample = weighting.filter(pcm[i * channels + c], state);
                sum += sample * sample;
            }
        }
        return std::isfinite(sum) && sum > 0 && -0.691 + 10.0 * std::log10(sum / filled) > -70.0;
    }
    Step step = Step::measuring;
    bool failed = false;
    unsigned press = 0; // the newest rematch this worker has seen, 0: the first match
};
}
