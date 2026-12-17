#pragma once
#include "ReferenceManualService.h"
#include "../src/reference_audition/ReferencePinnedSource.h"
#include <cmath>

namespace hypha::tests::reference_control
{
struct OrdinaryVersionBankTag {};
std::uint64_t ordinaryVersionBankActivation (Runtime&, OrdinaryVersionBankTag);
template <auto Observation> struct OrdinaryVersionBankActivationAccess
{
    friend std::uint64_t ordinaryVersionBankActivation (Runtime& runtime, OrdinaryVersionBankTag)
    { return (runtime.*Observation).activationStamp(); }
};
template struct OrdinaryVersionBankActivationAccess<&Runtime::bankRetirement>;
using OrdinaryRetirementTicket = reference_audition::PageRetirementObservation::Ticket;
reference_audition::AudioPages& ordinaryStandbyBank (Runtime&, OrdinaryVersionBankTag);
OrdinaryRetirementTicket observeOrdinaryRetirement (Runtime&, const reference_audition::AudioPages&, OrdinaryVersionBankTag);
bool sawOrdinaryRetirement (Runtime&, const OrdinaryRetirementTicket&, OrdinaryVersionBankTag);
template <auto Spare, auto Request, auto Saw> struct OrdinaryRetirementAccess
{
    friend reference_audition::AudioPages& ordinaryStandbyBank (Runtime& runtime, OrdinaryVersionBankTag)
    { return (runtime.*Spare)(); }
    friend OrdinaryRetirementTicket observeOrdinaryRetirement (Runtime& runtime, const reference_audition::AudioPages& bank, OrdinaryVersionBankTag)
    { return (runtime.*Request) (bank); }
    friend bool sawOrdinaryRetirement (Runtime& runtime, const OrdinaryRetirementTicket& ticket, OrdinaryVersionBankTag)
    { return (runtime.*Saw) (ticket); }
};
template struct OrdinaryRetirementAccess<&Runtime::nextPages, &Runtime::requestBankRetirementObservation,
                                         &Runtime::sawBankRetirementObservation>;
std::optional<std::uint64_t> stageOrdinaryFixturePages (reference_audition::AudioPages&, reference_audition::AudioPages&,
    std::uint64_t, std::uint64_t, OrdinaryVersionBankTag);
template <auto Stage> struct OrdinaryFixtureStageAccess
{
    friend std::optional<std::uint64_t> stageOrdinaryFixturePages (reference_audition::AudioPages& destination,
        reference_audition::AudioPages& donor, std::uint64_t destinationOpen, std::uint64_t donorOpen, OrdinaryVersionBankTag)
    { return (destination.*Stage) (donor, destinationOpen, donorOpen, 0); }
};
template struct OrdinaryFixtureStageAccess<&reference_audition::AudioPages::tryStageVersionPages>;
}

inline void testOrdinaryVersionOwnership (const juce::File& sandbox, ref::RuntimeV2Controller& runtime)
{
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile ("ordinary-version-ownership");
    require (root.createDirectory().wasOk(), "isolated ordinary Version fixture folder");
    const auto registered = root.getChildFile ("registered.wav");
    const auto newExport = root.getChildFile ("ordinary-reexport.wav");
    constexpr int frames = 2048;
    const auto exportWave = [&] (const juce::File& target, float amplitude)
    {
        juce::AudioBuffer<float> samples (2, frames);
        for (int n = 0; n < frames; ++n)
        {
            const auto value = (n % 2 == 0 ? amplitude : -amplitude);
            samples.setSample (0, n, value); samples.setSample (1, n, -value);
        }
        juce::WavAudioFormat wav;
        auto output = target.createOutputStream();
        require (output && output->openedOk(), "create each normal, new fixture WAVE");
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (output.release(), 48000, 2, 24, {}, 0));
        require (writer && writer->writeFromAudioSampleBuffer (samples, 0, frames), "write known ordinary PCM");
    };
    exportWave (registered, 0.125f);
    exportWave (newExport, 0.25f);
    const auto originalHash = juce::SHA256 (registered).toHexString();
    require (registered.getSize() == newExport.getSize() && originalHash != juce::SHA256 (newExport).toHexString(),
             "the same ordinary WAVE shape carries different PCM bytes");

    ref::RuntimeV2SourceRepository repository (root);
    auto receipt = std::make_shared<ref::RuntimeSource>();
    receipt->absolutePath = registered.getFullPathName();
    receipt->sourceFileSha256 = originalHash;
    receipt->audio = {48000, 2, frames};
    require (repository.readSourceRevision (*receipt, receipt->revision), "record the actual fixture file identity");
    auto& verifier = revision::service();
    const auto* active = &control::currentPagesFor (runtime, {});
    const auto activeOpen = active->openGeneration();
    const auto activation = control::ordinaryVersionBankActivation (runtime, {});
    const auto untouched = [&]
    {
        return &control::currentPagesFor (runtime, {}) == active && active->openGeneration() == activeOpen
            && control::ordinaryVersionBankActivation (runtime, {}) == activation;
    };
    require (!verifier.readVerifiedDevice (*receipt) && untouched(),
             "no verified fixture ownership and no active bank publication before selection");

    require (repository.verifySourceFile (*receipt, true).isEmpty(), "verify the real ordinary Version receipt");
    const auto firstProof = verifier.readVerifiedDevice (*receipt);
    require (firstProof && revision::equal (firstProof->revision, receipt->revision), "proof covers the actual verified revision");

    ref::AudioPages previous (ref::AudioPages::ServiceMode::manual), spare (ref::AudioPages::ServiceMode::manual);
    auto first = std::make_shared<revision::PinnedSource> (receipt);
    std::weak_ptr<revision::PinnedSource> oldOwner = first;
    require (previous.openPinned (std::move (first), repository, 48000, 2, false, 0).isEmpty(),
             "open the old reader under its ordinary owner");
    auto retained = previous.tryOpenedPinnedSource();
    const auto oldSnapshot = verifier.snapshotCache().prepared (*receipt);
    require (retained && retained->openGeneration == previous.openGeneration() && !oldOwner.expired(),
             "ordinary page owner is bound to the exact open generation");

    require (repository.verifySourceFile (*receipt, true).isEmpty(), "reselecting unchanged authorized bytes succeeds");
    const auto reselected = verifier.readVerifiedDevice (*receipt);
    require (reselected && reselected->generation == firstProof->generation && reselected->authority == firstProof->authority,
             "ordinary same-file reselection does not fabricate another device generation");
    auto detached = repository.prepareDetachedReader (receipt, *reselected);
    require (detached && detached != retained->owner
             && revision::equal (detached->openedRevision(), retained->owner->openedRevision())
             && verifier.snapshotCache().prepared (*receipt) == oldSnapshot && untouched(),
             "exact detached ownership neither replaces the old alias nor publishes to the live controller");
    std::weak_ptr<revision::PinnedSource> newOwner = detached;
    require (spare.openPinned (std::move (detached), repository, 48000, 2, false, 0).isEmpty() && untouched(),
             "opening a manual spare keeps the real active bank unchanged");

    auto spareView = spare.tryOpenedPinnedSource();
    require (spareView && !newOwner.expired(), "only the spare owns its new reader now");
    ref::AudioPages staged (ref::AudioPages::ServiceMode::manual);
    const auto standbyOpen = staged.openGeneration(), donorOpen = spareView->openGeneration;
    require (!control::stageOrdinaryFixturePages (staged, spare, standbyOpen + 1, donorOpen, {})
             && !control::stageOrdinaryFixturePages (staged, spare, standbyOpen, donorOpen + 1, {})
             && staged.openGeneration() == standbyOpen && spare.openGeneration() == donorOpen && untouched(),
             "wrong generation leaves both closed standby and prepared donor unchanged");
    const auto stagedOpen = control::stageOrdinaryFixturePages (staged, spare, standbyOpen, donorOpen, {});
    require (stagedOpen && *stagedOpen == standbyOpen + 1 && !spare.sourceOpen()
             && !staged.tryInspectVersionPosition (standbyOpen, 0) && untouched(),
             "only the exact inactive fixture bank receives the prepared owner and gains a new generation");
    const auto stagedPosition = staged.tryInspectVersionPosition (*stagedOpen, 0);
    auto stagedOwner = staged.tryOpenedPinnedSource();
    require (stagedPosition && stagedPosition->ready && stagedOwner && stagedOwner->owner == spareView->owner,
             "staging preserves the exact decoder owner and associates ready pages with the destination generation");
    juce::AudioBuffer<float> preparedBlock (2, 16);
    require (staged.renderCueResult (preparedBlock, 0, 0, frames, false, 1.0f, *stagedOpen)
                 == ref::AudioPages::RenderResult::rendered
             && std::abs (preparedBlock.getSample (0, 0) - 0.125f) < 1.0e-5f
             && std::abs (preparedBlock.getSample (1, 1) - 0.125f) < 1.0e-5f
             && untouched(), "staged private PCM still equals the verified wave; controller output stays unchanged");
    spareView.reset();
    previous.close();
    require (!previous.tryInspectVersionPosition (retained->openGeneration, 0)
             && !oldOwner.expired() && !newOwner.expired(), "old generation is closed but its explicit hold still owns it");
    retained.reset();
    require (oldOwner.expired() && !newOwner.expired(), "releasing the old reader does not release the spare reader");

    require (newExport.replaceFileIn (registered), "a normal different export replaces only the synthetic fixture file");
    ref::RuntimeFileRevision current;
    require (repository.readSourceRevision (*receipt, current) && !revision::sameObject (current, receipt->revision)
             && juce::SHA256 (registered).toHexString() != originalHash,
             "the new file has ordinary observed identity and actually different bytes");
    require (repository.verifySourceFile (*receipt, true) == "reference_source_changed"
             && !repository.prepareDetachedReader (receipt, *reselected)
             && verifier.snapshotCache().prepared (*receipt) == oldSnapshot && untouched(),
             "the old selection cannot adopt the changed file or publish new pages");

    staged.close();
    require (!staged.tryRequestVersionPosition (*stagedOpen, 0) && !newOwner.expired(),
             "closed standby rejects the staged generation while its explicit hold remains");
    stagedOwner.reset();
    require (newOwner.expired() && untouched(), "candidate release leaves the real active bank unchanged");
}

template <typename Feed>
inline void testOrdinaryVersionRetirement (ref::ReferenceComparisonController& c, ref::RuntimeV2Controller& runtime,
                                           bool versionWasSelected, const Feed& feed)
{
    namespace control = hypha::tests::reference_control;
    auto& active = control::currentPagesFor (runtime, {});
    auto& standby = control::ordinaryStandbyBank (runtime, {});
    const auto activeOpen = active.openGeneration(), standbyOpen = standby.openGeneration();
    const auto activation = control::ordinaryVersionBankActivation (runtime, {});
    require (versionWasSelected && runtime.hasOutputPath()
             && control::observeOrdinaryRetirement (runtime, active, {}).serial == 0,
             "an audible current Version does not receive a retirement ticket");

    c.selectA();
    // Use the actual comparison entry, without servicing a worker or closing a bank.
    for (int n = 0; n < 64 && runtime.hasOutputPath(); ++n) feed (true, false);
    require (!runtime.hasOutputPath(), "ordinary return completed; comparison will omit the Version renderer");
    const auto ticket = control::observeOrdinaryRetirement (runtime, standby, {});
    require (ticket.serial != 0 && ticket.openGeneration == standbyOpen
             && !control::sawOrdinaryRetirement (runtime, ticket, {}),
             "requesting an exact inactive generation is not itself evidence");
    require (!feed (true, false) && control::sawOrdinaryRetirement (runtime, ticket, {}),
             "the real A-only comparison callback acknowledges the exact inactive generation");
    auto stale = ticket;
    ++stale.openGeneration;
    require (!control::sawOrdinaryRetirement (runtime, stale, {}), "another open generation cannot reuse the witness");
    const auto replacement = control::observeOrdinaryRetirement (runtime, standby, {});
    require (replacement.serial != ticket.serial && !control::sawOrdinaryRetirement (runtime, ticket, {})
             && !control::sawOrdinaryRetirement (runtime, replacement, {}),
             "a new ticket has no acknowledgment inherited from a previous one");
    require (&control::currentPagesFor (runtime, {}) == &active && active.openGeneration() == activeOpen
             && standby.openGeneration() == standbyOpen
             && control::ordinaryVersionBankActivation (runtime, {}) == activation,
             "acknowledging retirement neither activates, closes, nor reopens either bank");
}
