// Included by ReferenceRuntimeV2Source.cpp after the local currentRevision definition.
    PrivateReattachCopy RuntimeV2SourceRepository::preparePrivateReattachCopy (
        const RuntimeSource& source, std::chrono::steady_clock::time_point deadline, const std::atomic<bool>& cancelled)
    {
        PrivateReattachCopy result;
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (auto hook = revision_detail::beforePrivateReattachOpenForTest.load()) hook();
       #endif
       #if JUCE_WINDOWS
        juce::ignoreUnused(source, deadline, cancelled);
        result.reason = "reference_reattach_choose_source";
        return result;
       #else
        juce::ignoreUnused(deadline,cancelled);
        const auto file = juce::File (source.absolutePath);
        RuntimeFileRevision first;
        if (!currentRevision (file, first))
        { result.reason = "reference_source_read_failed"; return result; }
        auto& cache = revision_detail::snapshotCache();
        auto previous = cache.prepared (source);
        if (previous && previous->hasPrivateCopy() && revision_detail::equal (previous->revision(), first))
        {
            result.reason = revision_detail::verify (source, currentRevision, result.revision, false, cache);
            if (result.reason.isEmpty() && revision_detail::equal (result.revision, first))
                result.snapshot = std::move (previous);
            else if (result.reason.isEmpty())
                result.reason = "reference_source_revalidating";
            return result;
        }
        result.reason = revision_detail::verify (source, currentRevision, result.revision, true,
            cache, &first, true, &result.snapshot);
        return result;
       #endif
    }

    std::uint64_t RuntimeV2SourceRepository::adoptPrivateReattachCopy (
        const RuntimeSource& source, const PrivateReattachCopy& result, std::uint64_t stamp)
    { return revision_detail::service().publishPrivateReattach (source, result, stamp); }
