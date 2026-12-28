#pragma once
#if defined (_WIN32) && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
#include "PostAppWinCapture.h"
#include "../HyphaThreadName.h"
#include "WinCompletedAppList.h"
#include "WinAppWorkerLaunch.h"
#include "WinHostWindowWatch.h"
#include "PostAppWinRestore.h"
#include "PostAppWaitPolicy.h"
#include "PostAppMatch.h"
#include "PostHelperProcessorPort.h"
#include "PostAppReplacementOffer.h"
#include "PostHelperProductFacts.h"
#include "PostHelperRefCommands.h"
#include "PostAppPickerKeyboardChoice.h"
#include "AppPickerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "../HyphaLanguage.h"
#include <chrono>
#include <algorithm>
#include <iterator>
#include <cmath>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
namespace hypha::app_compare
{
// The Windows endpoint is compiled into POST. No helper executable, IPC,
// download, saved process preference or system-wide loopback fallback.
// Only the processor's message thread owns commands, epochs and picker.
// The capture worker has a single immutable choice until it has joined.
class PostAppWinProductOwner final : public PostHelperProcessorPort, private WinCaptureSink
{
    using Commands = PostHelperRefCommands;
    using Event = Commands::Event;
    using Phase = Commands::Phase;
    using Request = Commands::Request;
    using Reason = PostHelperLifecycle::Reason;
    using Clock = std::chrono::steady_clock;
    using Match = PostAppMatch::Result;
    using VolumeNote = PostAppSnapshot::DirectVolume;
    enum class Job { none, listing, capturing };
    struct Pick { std::atomic<int> item { -1 }; };
    struct Preview
    {
        PostAppReplacementOffer offer;
        std::vector<WinAppSource> rows;
        WinListState list = WinListState::failed;
        std::atomic<bool> ready { false };
        std::shared_ptr<Pick> choice; // message thread only
        Clock::time_point displayDeadline {};
        bool expired = false; // message thread only; late list never selects
    };

public:
    PostAppWinProductOwner (RefOutput& destination, std::function<bool()> currentTwoMix)
        : route (destination), twoMix (std::move (currentTwoMix))
    {
        volumeKeeper = WinAppVolumeKeeper::shared();
        try { recovery = std::thread ([] { ::hypha::nameThisThread ("hypha-app-recv"); recoverWinAppVolume(); }); }
        catch (...) {} // no worker: leave any pending journal for the next admission
    }
    ~PostAppWinProductOwner() override
    {
        hostWindow.disarm();
        pick.reset();
        preview.reset();
        cancel.store (true);
        route.select (false);
        if (worker.joinable()) worker.join();
        if (previewWorker.joinable()) previewWorker.join();
        if (recovery.joinable()) recovery.join();
        route.stop();
        route.releaseMatchInputQuiescent();
    }
    // A direct in-process service, not a claim about a Mac helper signature.
    // The OS, exact process and first audio block are independently admitted.
    bool authenticatedProduct() const noexcept override { return static_cast<bool> (twoMix); }

    Request request (PostAppAction action) noexcept override
    {
        if (action == PostAppAction::choose) return beginChoice();
        if (action == PostAppAction::start) return Request::busy; // sole start follows the picker
        if (action != PostAppAction::listenA && action != PostAppAction::listenApp) resume.forget();
        const auto result = commands.request (action, epoch, PostHelperBundleAdmission::verified);
        if (result.result == Request::accepted)
        {
            if (result.effect.phase == Phase::retiring) retire();
            else applySelection();
        }
        return result.result;
    }

    Request previewReplacement() noexcept override
    {
        if (preview || previewWorker.joinable() || retiring
            || ! currentReplacement().generation) return Request::busy;
        try
        {
            notice = Reason::none;
            departedNotice = false;
            auto next = std::make_shared<Preview>();
            next->offer = currentReplacement();
            next->displayDeadline = Clock::now()+std::chrono::seconds(3);
            previewWorker = std::thread ([next] { ::hypha::nameThisThread ("hypha-app-view");
                next->list = fetchCompletedWinAppList (next->rows, winActiveAppSources);
                next->ready.store (true, std::memory_order_release);
            });
            preview = std::move (next);
        }
        catch (...) { return Request::unavailable; }
        return Request::accepted;
    }

    PostAppSnapshot snapshot() const noexcept override
    {
        auto state = commands.snapshot (authenticatedProduct(), host.hostLive, route.observedOutputEpoch());
        if (state.selectedPid > 1 && state.selectedPid == selected.pid)
        {
            selected.name.copyToUTF8 (state.selectedName.data(), state.selectedName.size());
            if (route.productFrameAccepted (epoch))
            {
                const auto accepted = route.matchProgress();
                state.matchPercent = accepted.percent;
                state.dawTicks = accepted.dawTicks;
                state.appTicks = accepted.appTicks;
                state.directVolume = volumeNote.load (std::memory_order_acquire);
                state.userVolumeChanges = userVolumeChanges.load (std::memory_order_relaxed);
            }
        }
        if (Clock::now() < noticeUntil && ! retiring) state.replacementFailure = notice;
        state.volumeNeedsHand = winVolumeNeedsHand();
        if (resume.pending()) winShowKeptChoice (state);
        return state;
    }

    void observeHost (PostAppHostFacts facts) noexcept override
    {
        host = facts;
        commands.observeReturnProof (host.aEpoch, host.aCallback, host.hostCallback, host.hostLive, host.idleDismissal);
        try { advance(); }
        catch (...) { fail (Event::launchFailed); }
        try { advanceReplacement(); }
        catch (...) { if (! previewWorker.joinable()) rejectReplacement (Reason::appListFailed); }
    }

private:
    RefOutput& route;
    const std::function<bool()> twoMix; // current normal UI context, not a source grant
    Commands commands;
    PostAppHostFacts host {};
    std::uint64_t epoch {};
    Job job = Job::none;
    std::thread worker, recovery;
    std::shared_ptr<WinAppVolumeKeeper> volumeKeeper;
    std::atomic<bool> cancel { false }, finished { false }, primed { false }, admitted { false };
    std::atomic<Match> measured { Match::pending };
    std::atomic<VolumeNote> volumeNote { VolumeNote::none };
    std::atomic<std::uint64_t> userVolumeChanges { 0 };
    bool retiring = false;
    WinListState listingState = WinListState::failed; // worker result: read only after join
    std::shared_ptr<Pick> pick;
    std::shared_ptr<Preview> preview;
    std::thread previewWorker;
    std::optional<WinAppSource> committedChoice; // from the actual explicit picker result only
    PostAppResumeChoice<WinAppSource> resume; // the picked app whose capture ran out of time
    std::atomic<bool> reading { false };      // the current stream has started
    juce::Component::SafePointer<juce::Component> pickerAnchor; // only an addressable focused APP button
    std::vector<WinAppSource> sources;
    WinAppSource selected;
    // A live, explicitly confirmed process is a ranking hint only. Never saved.
    std::uint32_t previousChoicePid {};
    std::uint64_t previousChoiceBirth {};
    std::uint32_t sampleRate {};
    std::uint64_t armedHostGeneration {};
    Commands::SourceEvidence proof {};
    WinCaptureEnd ending = WinCaptureEnd::unavailable;
    std::unique_ptr<PostAppMatch> comparison; // capture worker only, never reset by listenA/listenApp
    WinHostWindowWatch hostWindow { [this] { hostWindowClosed(); } };

    // The process may end right after this returns: wait until the capture has
    // given the app its own level back. It answers a stop within a few 10 ms.
    void hostWindowClosed() noexcept
    {
        hostWindow.disarm();
        if (job != Job::capturing) return;
        fail (Event::ownerLost);
        for (const auto until = Clock::now() + std::chrono::seconds (2);
             ! finished.load (std::memory_order_acquire) && Clock::now() < until;)
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }

    void retire() noexcept
    {
        pick.reset();             // a delayed result can no longer name a source
        if (preview && ! previewWorker.joinable()) preview.reset();
        committedChoice.reset();
        pickerAnchor = nullptr;
        admitted.store (false);
        cancel.store (true);
        route.select (false);     // restore A before worker retirement
        retiring = true;
    }
    void fail (Event reason) noexcept
    {
        if (! retiring && commands.observe (epoch, reason).effect.phase == Phase::retiring)
            retire();
    }
    void applySelection() noexcept
    {
        if (! retiring && commands.listening() && route.productFrameAccepted (epoch))
            commands.syncSelection (route);
    }

    PostAppReplacementOffer currentReplacement() const noexcept
    {
        if (retiring || job != Job::capturing || ! twoMix || ! twoMix()
            || ! route.productFrameAccepted (epoch) || route.matchPercent() != 100)
            return {};
        const auto current = commands.snapshot (authenticatedProduct(), host.hostLive, route.observedOutputEpoch());
        if (showsAppReturnPending (current) || current.selectedPid != selected.pid) return {};
        return {current.generation, current.selectedPid};
    }

    Reason notice = Reason::none;
    Clock::time_point noticeUntil {};
    void advanceReplacement()
    {
        if (! preview) return;
        if (! preview->choice && ! preview->expired && Clock::now() >= preview->displayDeadline)
        {
            preview->expired = true;
            notice = Reason::appListFailed;
            noticeUntil = Clock::now()+std::chrono::seconds(5);
        }
        if (!preview->ready.load(std::memory_order_acquire)) return; // never block the kept comparison
        if (previewWorker.joinable()) previewWorker.join();
        if (preview->expired) { preview.reset(); return; }
        if (! preview->offer.matches (currentReplacement()))
        {
            preview.reset();
            return;
        }
        if (preview->list != WinListState::ready)
            return rejectReplacement (PostAppReplacementOffer::failure (preview->list));
        if (! preview->choice)
        {
            promotePreviousChoice (preview->rows);
            preview->choice = displaySources (preview->rows, nullptr);
            return;
        }
        const int item = preview->choice->item.load();
        if (item < 0) return;
        const auto row = preview->offer.row (item, preview->rows.size());
        if (! row) return rejectReplacement (Reason::none); // Escape or Cancel
        if (! winCurrentSource (preview->rows[*row])) return listReplacementAgainAfterDeparture();
        auto name = shownName (preview->rows, preview->rows[*row]);
        auto chosen = std::move (preview->rows[*row]);
        chosen.name = std::move (name);
        preview.reset();
        if (request (PostAppAction::change) == Request::accepted)
        {
            route.chooseDifferentApp(); // used by the existing explicitly committed change
            committedChoice.emplace (std::move (chosen));
        }
        else rejectReplacement (Reason::startFailure);
    }

    Request beginChoice (std::optional<WinAppSource> confirmed = {}) noexcept
    {
        if (retiring || job != Job::none || pick) return Request::busy;
        if (epoch == UINT32_MAX || ! authenticatedProduct()) return Request::unavailable;
        const auto d = commands.request (PostAppAction::choose, epoch + 1, PostHelperBundleAdmission::verified);
        if (d.result != Request::accepted) return d.result;
        ++epoch;
        notice = Reason::none;
        departedNotice = false;
        winVolumeChoiceStarted();
        pickerAnchor = nullptr;
        if (auto* focused = juce::Component::getCurrentlyFocusedComponent();
            focused && focused->getComponentID() == "reference-app-app" && focused->isShowing())
            pickerAnchor = focused;
        volumeNote.store (VolumeNote::none);
        userVolumeChanges.store (0);
        cancel.store (false);
        finished.store (false);
        sources.clear();
        listingState = WinListState::failed;
        try
        {
            if (confirmed)
            {
                sources.push_back (std::move (*confirmed)); // validated again by acceptChoice
                listingState = WinListState::ready;
                if (! acceptCompletedList()) return Request::unavailable;
                acceptChoice (1, false);
                return Request::accepted;
            }
            startListing();
        }
        catch (...) { fail (Event::launchFailed); return Request::unavailable; }
        return Request::accepted;
    }

    bool acceptCompletedList() noexcept
    {
        if (listingState == WinListState::failed) { fail (Event::appListFailed); return false; }
        if (listingState == WinListState::empty) { fail (Event::noEligibleAppListed); return false; }
        if (commands.observe (epoch, Event::helloVerified).effect.phase != Phase::choosing)
        { fail (Event::ownerLost); return false; }
        return true;
    }

    void showChoice()
    {
        if (acceptCompletedList())
        {
            promotePreviousChoice (sources);
            pick = displaySources (sources, pickerAnchor.getComponent());
        }
        pickerAnchor = nullptr;
    }

    #include "PostAppWinPickerMenu.h"

    void acceptChoice (int choice, bool pressed)
    {
        pick.reset();
        if (choice <= 0 || static_cast<size_t> (choice) > sources.size())
        {
            (void) commands.observeChoiceCancelled (epoch);
            return retire();
        }
        selected = sources[static_cast<size_t> (choice - 1)];
        selected.name = shownName (sources, selected);
        sources.clear();
        if (! winCurrentSource (selected))
            return pressed ? listAgainAfterDeparture() : fail (Event::sourceClosed);
        proof = { static_cast<int> (selected.pid), selected.birth100ns / 10000000u,
                  static_cast<std::uint32_t> ((selected.birth100ns % 10000000u) / 10u), true, true };
        if (commands.observeChoice (epoch, proof).effect.phase != Phase::ready)
            return fail (Event::ownerLost);
        previousChoicePid = selected.pid;
        previousChoiceBirth = selected.birth100ns;
        // The APP range is not the MEASURE/VU range. Use the same exact-rate
        // decision as native APP admission before asking the capture worker to start.
        const auto native = nativeFormat (host.hostRateHz);
        if (native.rateHz == 0 || ! host.hostFormatGeneration)
            return fail (host.hostRateHz != 0 ? Event::unsupportedHostRate : Event::launchFailed);
        sampleRate = native.rateHz;
        armedHostGeneration = host.hostFormatGeneration;
        if (commands.request (PostAppAction::start, epoch, PostHelperBundleAdmission::verified)
                .effect.phase != Phase::preparing) return fail (Event::launchFailed);
        primed.store (false);
        reading.store (false);
        admitted.store (false);
        measured.store (Match::pending);
        finished.store (false);
        ending = WinCaptureEnd::unavailable;
        if (! startWinAppWorker ([&] {
            worker = std::thread ([this]
            { ::hypha::nameThisThread ("hypha-app-comp");
                try { ending = runWinAppCapture (selected, sampleRate, epoch, armedHostGeneration, route, cancel, *this); }
                catch (...) { ending = WinCaptureEnd::unavailable; }
                comparison.reset();
                finished.store (true, std::memory_order_release);
            });
        }, [&]() noexcept {
            finished.store (true, std::memory_order_release);
            fail (Event::launchFailed);
        })) return;
        job = Job::capturing;
        hostWindow.arm();
    }

    void directVolume (VolumeNote note, std::uint64_t changes) noexcept override
    {
        userVolumeChanges.store (changes, std::memory_order_relaxed);
        volumeNote.store (note, std::memory_order_release);
    }

    // WASAPI thread: no JUCE popup, processor access, command or lifetime change.
    bool service (bool hasFirstPacket) noexcept override
    {
        if (cancel.load()) return false;
        reading.store (true, std::memory_order_release);
        if (! hasFirstPacket) return true;
        if (! primed.load()) primed.store (true, std::memory_order_release);
        if (! admitted.load (std::memory_order_acquire)) return true;
        try
        {
            if (! comparison)
                comparison = std::make_unique<PostAppMatch> (epoch, PostAppMatch::Clock::now());
            const auto result = comparison->service (route, PostAppMatch::Clock::now());
            measured.store (result);
            return result == Match::pending || result == Match::matched;
        }
        catch (...) { measured.store (Match::failed); return false; }
    }

    void completeCapture() noexcept
    {
        if (ending == WinCaptureEnd::outputInvalidated) return fail (Event::windowsOutputInvalidated);
        if (ending == WinCaptureEnd::recordsFull) return fail (Event::volumeRecordsFull);
        if (ending == WinCaptureEnd::volumesDiffer) return fail (Event::volumeLevelsDiffer);
        switch (measured.load())
        {
            case Match::insufficientHeadroom: return fail (Event::matchLimited);
            case Match::noSignal: return fail (Event::noSignal);
            case Match::expired: return fail (Event::timedOut);
            default: break;
        }
        if (ending == WinCaptureEnd::timeout)
        {
            if (winTimeoutKeepsChoice (ending, reading.load(), twoMix()))
                resume.keep (selected, { armedHostGeneration, epoch },
                             commands.listening() || route.everHeard (epoch), Clock::now());
            return fail (Event::timedOut);
        }
        using Ending = Commands::CaptureEnding;
        const auto reason = ending == WinCaptureEnd::denied ? Ending::permissionDenied
                          : ending == WinCaptureEnd::sourceExited ? Ending::sourceExited
                                                                  : Ending::stoppedOrUnknown;
        (void) commands.observeCaptureEnded (epoch, proof, reason);
        retire();
    }

    bool hostFormatChanged() const noexcept
    { return host.hostRateHz != sampleRate || host.hostFormatGeneration != armedHostGeneration; }
    void failHostFormat() noexcept { fail (host.hostRateHz != 0 ? Event::hostRateChanged : Event::ownerLost); }
    void advance()
    {
        if (job != Job::none && finished.load (std::memory_order_acquire))
        {
            worker.join();
            const auto was = job;
            job = Job::none;
            if (! retiring)
            {
                if (was == Job::listing) return showChoice();
                if (hostFormatChanged()) failHostFormat(); // first: nothing is carried across it
                else completeCapture();
            }
        }
        if (retiring)
        {
            hostWindow.disarm();
            if (job != Job::none || ! route.readerFenced()) return;
            route.releaseMatchInputQuiescent();
            sources.clear();
            selected = {};
            proof = {};
            retiring = false;
            auto chosen = std::exchange (committedChoice, {});
            if (commands.observe (epoch, Event::quiescent).verifyForChange
                && beginChoice (std::move (chosen)) != Request::accepted)
                rejectReplacement (Reason::startFailure);
            return;
        }
        if (job == Job::none && ! pick)
            if (auto again = resume.take (Clock::now(), { host.hostFormatGeneration, epoch })) // DAW plays meanwhile
            {
                if (twoMix() && beginChoice (std::move (again)) != Request::accepted) rejectReplacement (Reason::startFailure);
                return;
            }
        if (pick)
        {
            const auto picked = pick->item.load();
            if (picked >= 0) acceptChoice (picked, true);
            return;
        }
        if (job != Job::capturing) return;
        if (hostFormatChanged()) return failHostFormat();
        if (! primed.load (std::memory_order_acquire) || ! route.productFrameAccepted (epoch)) return;
        if (commands.preparingCurrentSource (epoch))
        {
            const auto next = commands.observeCaptureReady (epoch, proof,
                Commands::CaptureAdmission::userPermitted, true);
            if (next.effect.phase != Phase::armed) return fail (Event::ownerLost);
            route.select (true); // measurement only until PostAppMatch publishes an admitted plan
            admitted.store (true, std::memory_order_release);
        }
        if (measured.load() == Match::matched)
        {
            (void) commands.observeAudioOutput (route.observedOutputEpoch(), host.hostLive);
            applySelection();
        }
    }
};
}
#endif
