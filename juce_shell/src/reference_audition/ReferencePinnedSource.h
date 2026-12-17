#pragma once
#include "ReferenceSourceRevisionService.h"
#include "ReferenceSourceSnapshot.h"

namespace hypha::reference_audition::revision_detail
{
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER) || defined(KIRIN_HYPHA_TEST_WALL_CLOCK)
inline std::atomic<void (*) (const RuntimeSource&)> sourcePageOpenHookForTest { nullptr };
inline std::atomic<bool> reattachPrivateCopyOnlyForTest { false };
inline std::atomic<void (*)()> beforePrivateReattachOpenForTest { nullptr };
#endif
inline bool reattachNeedsPrivateCopy() noexcept
{
#if JUCE_MAC
 #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    return reattachPrivateCopyOnlyForTest.load();
 #else
    return false;
 #endif
#else
    return true; // No cancellable direct-device reader on this platform.
#endif
}
class PinnedSource final
{
public:
    explicit PinnedSource (std::shared_ptr<const RuntimeSource> sourceIn)
        : source (std::move (sourceIn)), authority (service().watch (*source)), snapshot (snapshotFor (*source))
    {
        openSnapshot();
    }
    static std::shared_ptr<PinnedSource> openPreparedPrivateCopy (std::shared_ptr<const RuntimeSource> source)
    {
        auto copy = snapshotCache().prepared (*source);
        if (!copy || !copy->hasPrivateCopy()) return {};
        return std::shared_ptr<PinnedSource> (new PinnedSource (std::move (source), std::move (copy), false));
    }
    const RuntimeSource& receipt() const noexcept { return *source; }
    const std::shared_ptr<SourceSnapshot>& openedSnapshot() const noexcept { return snapshot; }
    void adoptForPlayback() const noexcept { adopted.store (true, std::memory_order_release); }
    void limitStandbyReads (const std::shared_ptr<DeviceReadWindow>& window)
    {
       #if JUCE_MAC
        if (auto* direct = dynamic_cast<VerifiedInput*> (file.get()))
            direct->standbyInput = [window, path = juce::File (source->absolutePath)]() -> std::shared_ptr<DeviceIO>
            {
                if (window->adopted.load() || DeviceIO::forPath (path)) return {};
                return std::make_shared<DeviceIO> (path.getFullPathName(), window->deadline, window->cancelled);
            };
       #else
        juce::ignoreUnused (window);
       #endif
    }
    bool hasPrivateCopy() const noexcept { return snapshot->hasPrivateCopy(); }
    RuntimeFileRevision openedRevision() const { return snapshot->revision(); }
    const std::optional<VerifiedDevice>& openedDevice() const noexcept { return device; }
    std::unique_ptr<juce::InputStream> input()
    {
        if (file) return std::make_unique<SharedInput> (file, snapshot);
        return std::make_unique<juce::MemoryInputStream> (nullptr, 0, false);
    }
    bool sameIdentity() const { return file != nullptr; }
    bool readSucceeded()
    {
        auto* direct = dynamic_cast<VerifiedInput*> (file.get());
        if (direct == nullptr) return true;
        const auto failures = direct->failureCount();
        const bool succeeded = failures == observedFailures;
        observedFailures = failures; return succeeded;
    }
    bool verified (const RuntimeV2SourceRepository& repository, RuntimeFileRevision& revision) const
    {
        if (!sameIdentity()) return false;
        // The monitor is shared and asynchronous; no NAS stat is performed by a page fill.
        repository.verifySourceRevision (*source);
        if (authority->unavailable.load (std::memory_order_acquire) != 0) return false;
        if (detached && !adopted.load (std::memory_order_acquire))
        {
            const auto current = service().readVerifiedDevice (*source);
            if (!current || !device || !sameProof (*current, *device)) return false;
            revision = device->revision;
            return true;
        }
        revision = source->revision;
        return true;
    }
    std::shared_ptr<void> authorityOwner() const { return authority; }
    const std::atomic<std::uint64_t>* invalidation() const noexcept { return &authority->unavailable; }
    std::uint64_t initialInvalidation() const noexcept { return 0; }
    bool wasRejected() const noexcept { return file == nullptr; }
private:
    friend class hypha::reference_audition::RuntimeV2SourceRepository;
    static bool sameProof (const VerifiedDevice& a, const VerifiedDevice& b)
    {
        return a.authority == b.authority && a.generation == b.generation
            && a.invalidation == b.invalidation && equal (a.revision, b.revision);
    }

    // Off-thread, not in the callback or the controller's refresh loop. Neither
    // a successful pin nor its destruction changes either AudioPages bank or an alias.
    static std::shared_ptr<PinnedSource> prepareDetached (std::shared_ptr<const RuntimeSource> source,
                                                           const VerifiedDevice& expected, PathRevision path)
    {
        if (!source) return {};
        const auto before = service().readVerifiedDevice (*source);
        if (!before || !sameProof (*before, expected)) return {};
        RuntimeFileRevision checked, observed;
        std::shared_ptr<SourceSnapshot> copy;
        if (verify (*source, path, checked, true, snapshotCache(), &expected.revision, true, &copy).isNotEmpty()
            || !copy || !equal (checked, expected.revision))
            return {};
        auto result = std::shared_ptr<PinnedSource> (new PinnedSource (std::move (source), std::move (copy)));
        if (!result->sameIdentity() || !result->device || !sameProof (*result->device, expected)
            || !path (juce::File (result->receipt().absolutePath), observed) || !equal (observed, expected.revision))
            return {};
        const auto after = service().readVerifiedDevice (result->receipt());
        if (!after || !sameProof (*after, expected)) return {};
        return result;
    }

    PinnedSource (std::shared_ptr<const RuntimeSource> sourceIn, std::shared_ptr<SourceSnapshot> snapshotIn,
                  bool detachedIn = true)
        : source (std::move (sourceIn)), authority (service().watch (*source)),
          snapshot (std::move (snapshotIn)), detached (detachedIn)
    {
        openSnapshot();
        if (auto* direct = dynamic_cast<VerifiedInput*> (file.get()); direct && !direct->available())
            file.reset();
    }

    void openSnapshot()
    {
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER) || defined(KIRIN_HYPHA_TEST_WALL_CLOCK)
        if (auto hook = sourcePageOpenHookForTest.load()) hook (*source);
#endif
        file = snapshot->open();
        if (!file) return;
        if (auto* direct = dynamic_cast<VerifiedInput*> (file.get()); direct && !direct->available()) return;
        auto observed = service().readVerifiedDevice (*source);
        if (observed && observed->authority == authority && equal (observed->revision, snapshot->revision()))
            device = std::move (observed);
    }

    std::shared_ptr<const RuntimeSource> source;
    std::shared_ptr<Authority> authority;
    std::shared_ptr<SourceSnapshot> snapshot;
    const bool detached = false;
    mutable std::atomic<bool> adopted {false};
    std::shared_ptr<juce::InputStream> file;
    std::optional<VerifiedDevice> device;
    std::uint64_t observedFailures = 0;
};
}
