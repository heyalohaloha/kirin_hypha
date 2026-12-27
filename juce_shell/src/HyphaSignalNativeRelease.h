#pragma once
// Included once inside the native callback owner (HyphaSignalNativeCallback.h).
    // Serial POST callback, before its block: the output is not muted any more.
    void endPostCommand() noexcept
    {
        commands.withRealtime ([] (NativeCommand& command) {
            if (command.post != nullptr) kirin_hypha_signal_post_rt_end (command.post);
        });
    }
    BlockOutcome releaseWithoutAudio (std::uint32_t frames) noexcept
    {
        BlockOutcome outcome;
        commands.withRealtime ([&] (NativeCommand& command) {
            takeEndPress (command);
            if (command.lifetime->publishedTogether.load (std::memory_order_acquire))
                outcome = advanceReleaseOnly (command, frames);
        });
        return outcome;
    }
    template <typename Sample>
    bool withoutUsableNativePath (juce::AudioBuffer<Sample>& audio, bool post, bool offline = false,
                                  std::uint32_t rate = 0) noexcept
    {
        if (post && ! offline)
        {
            auto result = releaseWithoutAudio (static_cast<std::uint32_t> (std::max (0, audio.getNumSamples())));
            if (result.postCleared) { returnFade.muted(); audio.clear(); return true; }
            const bool fading = returnFade.active();
            return ! returnFade.pass (audio, rate) || fading;
        }
        commands.withRealtime ([&] (NativeCommand& command) {
            if (! command.lifetime->publishedTogether.load (std::memory_order_acquire)) return;
            if (post && command.post != nullptr) kirin_hypha_signal_post_rt_invalidate (command.post);
            else if (! post && command.pre != nullptr)
            {
                command.publishPreReadout (0);
                kirin_hypha_signal_pre_rt_invalidate (command.pre);
            }
        });
        return false;
    }
private:
    // The qualification build has no endpoint hold: there the user's press ends the command
    // itself, at the start of the next callback, whatever its shape.
    static void takeEndPress (NativeCommand& command) noexcept
    {
       #if defined (KIRIN_HYPHA_U07Q)
        if (command.post != nullptr && command.endPressed.exchange (false))
            kirin_hypha_signal_post_rt_end (command.post);
       #else
        juce::ignoreUnused (command);
       #endif
    }
    BlockOutcome advanceReleaseOnly (NativeCommand& command, std::uint32_t frames) noexcept
    {
        BlockOutcome outcome;
        if (! command.post || command.finished.load (std::memory_order_acquire)) return outcome;
        command.lifetime->detach (EndCause::blockShape); // withdraw PRE before progressing release only
        if (! command.postFence.load (std::memory_order_relaxed))
        {
            kirin_hypha_signal_post_rt_invalidate (command.post);
            return outcome;
        }
        // Asked for an empty callback too: the command may have ended in the block before.
        const auto status = kirin_hypha_signal_post_rt_release_only (command.post, frames);
        outcome.isolated = outcome.postCleared = status != 0;
        outcome.release = kirin_hypha_signal_post_rt_released (command.post);
        activeTail.store (outcome.isolated, std::memory_order_release);
        command.postFence.store (outcome.isolated, std::memory_order_release);
        outputOwned.store (outcome.isolated, std::memory_order_release);
        if (! outcome.isolated) command.finished.store (true, std::memory_order_release);
        return outcome;
    }
public:
