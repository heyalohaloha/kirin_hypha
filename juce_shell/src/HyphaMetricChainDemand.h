#pragma once
#include "HyphaUiPreferences.h"
#include "HyphaMetricChainOwner.h"
#include "HyphaMetricDemandReader.h"
#include "HyphaVuCalibrationFile.h"
#include <optional>

namespace hypha::metric_needle
{
// PRE requests the existing POST-owned Reference worker, never a second reader.
// Files are keyed by the established chain locator, so this also works across
// separate PRE/POST plugin images/processes. Non-RT control/message thread only.
class ChainDemand final
{
public:
    explicit ChainDemand (juce::File directory = ui_preferences::defaultFile().getSiblingFile ("metric-demand"))
        : root (std::move (directory)), token (juce::Uuid().toString()), requestReader(root) {}
    ~ChainDemand() { ui_write::Queue::cancel(ownerLifetime); if (deferredMode) ui_write::Queue::cancel(demandLifetime); else withdraw(); }
    std::shared_ptr<void> ownership (const juce::String& scope)
    {
        if (scope != ownedScope) { owner.reset(); ownedScope = scope; }
        if (!validScope (scope)) return {};
        if (!owner) {
            auto next = std::make_shared<ChainOwner> (root.getChildFile (scope).getChildFile ("owner.lock"));
            if (next->acquired()) owner = std::move (next);
        }
        return owner;
    }
    std::shared_ptr<void> deferredOwnership (const juce::String& scope, bool selected = true)
    {
        if (scope != ownedScope || selected != ownerSelected)
        {
            ownerSelected = selected;
            ui_write::Queue::cancel(ownerLifetime);
            ownerLifetime = ui_write::Queue::lifetime();
            ownerPending.reset(); ownerResult.reset(); owner.reset(); ownedScope = scope;
        }
        if (!validScope(scope)) return {};
        if (owner) return owner;
        if (ownerPending && ui_write::Queue::finished(ownerPending))
        {
            // Receipt is published after the worker stores the result. Resetting the
            // generation drops any stale result without touching processor live state.
            if (ui_write::Queue::persisted(ownerPending)) owner = *ownerResult;
            ownerPending.reset(); ownerResult.reset();
            if (owner) return owner;
        }
        if (!ownerPending)
        {
            const auto file = root.getChildFile(scope).getChildFile("owner.lock");
            auto result = std::make_shared<std::shared_ptr<ChainOwner>>();
            ownerResult = result;
            ownerPending = ui_write::Queue::shared().submit(file.getFullPathName().toStdString(),
                "claim:" + token.toStdString(), false, ownerLifetime, [file,result](const ui_write::Queue::Guard& valid)
                {
                    if (!valid()) return false;
                    auto candidate = std::make_shared<ChainOwner>(file);
                    if (!candidate->acquired() || !valid()) return false;
                    *result = std::move(candidate);
                    return true;
                });
        }
        return {};
    }

    std::shared_ptr<void> currentOwnership (const juce::String& scope) const
    { return scope == ownedScope ? owner : nullptr; }
    // Callers revoke the controller lease before releasing an ineligible owner.
    // Detached work keeps its own lease until cancellation has really completed.
    std::shared_ptr<void> selectionOwnership (const juce::String& scope, bool selected, bool wanted)
    { return ownership (selected && wanted ? scope : juce::String {}); }
    std::shared_ptr<void> deferredSelectionOwnership (const juce::String& scope, bool selected, bool wanted)
    { return deferredOwnership(selected && wanted ? scope : juce::String {}, selected); }
    bool serviceDue (juce::int64 now = juce::Time::currentTimeMillis())
    {
        if (lastService > 0 && now >= lastService && now - lastService < 250) return false;
        lastService = now; return true;
    }
    void local (bool value) noexcept { localRequested = value; }
    bool local() const noexcept { return localRequested; }
    void request (const juce::String& scope, std::uint32_t rate, std::uint32_t channels,
                  bool wanted, juce::int64 now = juce::Time::currentTimeMillis(), bool deferred = false)
    {
        deferredMode = deferred;
        if (scope != requestedScope || rate != requestedRate || channels != requestedChannels || !wanted)
        { withdraw(); requestedScope = scope; requestedRate = rate; requestedChannels = channels; }
        if (!wanted || !validScope (scope) || !validFormat (rate, channels)) return;
        if (lastWrite > 0 && now >= lastWrite && now - lastWrite < 250) return;
        const auto directory = root.getChildFile (scope);
        const auto text = juce::String ("KHMD1\n") + scope + "\n" + juce::String (rate) + " "
            + juce::String (channels) + " " + juce::String (now) + "\n";
        const auto target = directory.getChildFile (token + ".req");
        if (deferred)
        {
            vu_calibration::publishLeaseText(root, target, text, demandLifetime);
            ownFile = target; lastWrite = now;
            return;
        }
        if (root.isSymbolicLink() || directory.isSymbolicLink() || directory.createDirectory().failed()
            || root.isSymbolicLink() || directory.isSymbolicLink()) return;
        if (vu_calibration::writeAtomicText (target, text)) { ownFile = target; lastWrite = now; }
    }
    bool requested (const juce::String& scope, std::uint32_t rate, std::uint32_t channels,
                    juce::int64 now = juce::Time::currentTimeMillis()) const
    {
        if (!validScope (scope) || !validFormat (rate, channels)) return false;
        if (root.isSymbolicLink() || root.getChildFile (scope).isSymbolicLink()) return false;
        const auto directory = root.getChildFile (scope);
        const auto live = [&] (const juce::File& file)
        {
            const auto lease=demand_read::read(root,{scope,rate,channels},file);
            return lease && lease->live(now);
        };
        // Cache one live peer, never its validity: revalidate its lease each tick.
        // Scan at most 63 additional contents, rotating past crash leftovers.
        if (live (lastPeer)) return true;
        lastPeer = juce::File {};
        if (iteratorDirectory != directory)
        {
            peers.reset(); iteratorDirectory = directory;
        }
        if (!peers || *peers == juce::RangedDirectoryIterator{})
            peers.emplace(directory, false, "*.req", juce::File::findFiles);
        // Incremental enumeration avoids building an unbounded array. Retain the
        // previous stricter 63-content limit (well below the 200-entry ceiling).
        for (std::size_t n=0; n<63 && *peers!=juce::RangedDirectoryIterator{}; ++n)
        {
            const auto file=(**peers).getFile();
            ++(*peers);
            if (live(file)) { lastPeer=file; return true; }
        }
        return false;
    }
    bool deferredRequested(const juce::String& scope,std::uint32_t rate,std::uint32_t channels,
                           juce::int64 now=juce::Time::currentTimeMillis())
    { return requestReader.wanted({scope,rate,channels},now); }
    void clearDeferredRequest() noexcept { requestReader.invalidate(); }
    void withdraw()
    {
        if (deferredMode)
        {
            ui_write::Queue::cancel(demandLifetime);
            demandLifetime = ui_write::Queue::lifetime();
            // Normal withdrawal remains ordered after earlier publication. Closing
            // the instance cancels its short-life work instead; disk lease expires.
            if (ownFile != juce::File {})
            {
                const auto target = ownFile;
                ui_write::Queue::shared().submit(target.getFullPathName().toStdString(), {},
                    false, demandLifetime, [target](const ui_write::Queue::Guard& valid)
                    { return valid() && !target.isSymbolicLink() && target.deleteFile(); });
            }
        }
        else if (ownFile != juce::File {}) ownFile.deleteFile();
        ownFile = juce::File {}; lastWrite = 0;
    }
private:
    static bool validScope (const juce::String& scope)
    { return scope.length() == 64 && scope.containsOnly ("0123456789abcdef"); }
    static bool validFormat (std::uint32_t rate, std::uint32_t channels)
    { return rate >= 8000 && rate <= 384000 && rate % 10 == 0 && (channels == 1 || channels == 2); }
    bool deferredMode = false;
    ui_write::Lifetime demandLifetime = ui_write::Queue::lifetime();
    juce::File root, ownFile;
    mutable juce::File lastPeer;
    mutable juce::File iteratorDirectory;
    mutable std::optional<juce::RangedDirectoryIterator> peers;
    juce::String token, requestedScope;
    std::uint32_t requestedRate = 0, requestedChannels = 0;
    juce::int64 lastWrite = 0, lastService = 0;
    bool localRequested = false;
    bool ownerSelected = false;
    ui_write::Lifetime ownerLifetime = ui_write::Queue::lifetime();
    ui_write::Receipt ownerPending;
    std::shared_ptr<std::shared_ptr<ChainOwner>> ownerResult;
    juce::String ownedScope;
    std::shared_ptr<ChainOwner> owner;
    demand_read::Reader requestReader;
};
}
