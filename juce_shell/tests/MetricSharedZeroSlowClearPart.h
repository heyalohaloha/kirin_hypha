// Select, show a value, deselect, with a slow disk: what stays on disk is "nothing", although
// the processor lets go of the chain right after it queues the clear.
void slowClearSurvivesDeselection()
{
    using Queue = hypha::ui_write::Queue;
    const auto drain = []
    {
        auto fence = Queue::shared().submit ("fixture-clear-fence", "", true, {}, [] (const Queue::Guard&) { return true; });
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (30);
        while (! Queue::finished (fence) && std::chrono::steady_clock::now() < end)
            std::this_thread::yield();
        require (Queue::persisted (fence), "slow clear fixture drained");
    };
    for (const int delay : { 1, 5, 1001 })
        for (const bool updateQueuedFirst : { false, true })
        {
            Fixture fixture;
            {
                ChainDemand demand (fixture.root.getChildFile ("demand"));
                SharedMetricZero writer (fixture.root);
                std::shared_ptr<void> lease;
                for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (30);
                     lease == nullptr && std::chrono::steady_clock::now() < until;)
                {
                    lease = demand.deferredSelectionOwnership (scope, true, true);
                    if (lease == nullptr) std::this_thread::yield();
                }
                require (lease != nullptr, "slow clear: selected owner");
                require (writer.publish (scope, example(), instant, false, lease), "value accepted");
                drain();
                const auto onDisk = [&] (juce::int64 at)
                {
                    return SharedMetricZero::decoded (scope, Face::psr, 48000, 2,
                        fixture.file (Face::psr).loadFileAsString(), at).status;
                };
                require (onDisk (instant) == Status::ready, "value is shown before the deselection");
                Queue::shared().submit ("fixture-slow-disk", "", true, {}, [delay] (const Queue::Guard&)
                    { std::this_thread::sleep_for (std::chrono::milliseconds (delay)); return true; });
                if (updateQueuedFirst)
                    require (writer.publish (scope, example(), instant + 250, false, lease), "update accepted");
                SharedReferenceZero none; none.face = Face::psr; none.status = Status::unavailable;
                none.rate = 48000; none.channels = 2; none.generation = 8;
                require (writer.publish (scope, none, instant + 500, true, lease), "clear accepted");
                lease.reset();
                require (! demand.deferredSelectionOwnership (scope, false, false), "deselected");
                drain();
                require (onDisk (instant + 500) == Status::unavailable, "the last publication is nothing");
                ChainDemand successor (fixture.root.getChildFile ("demand"));
                std::shared_ptr<void> next;
                for (const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (30);
                     next == nullptr && std::chrono::steady_clock::now() < until;)
                {
                    next = successor.deferredSelectionOwnership (scope, true, true);
                    if (next == nullptr) std::this_thread::yield();
                }
                require (next != nullptr, "the clear let go of the chain once written");
                next.reset();
                require (! successor.deferredSelectionOwnership (scope, false, false), "successor releases");
            }
            drain();
            hypha::tests::recordPathsBeforeRemoval (fixture.root);
        }
}
