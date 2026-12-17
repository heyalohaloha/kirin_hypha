#pragma once
#if defined (_WIN32) && defined (HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
#include "PostAppWinCapture.h"
#include "PostAppWinRestore.h"
#include "PostAppMatch.h"
#include "PostHelperProcessorPort.h"
#include "PostHelperRefCommands.h"
#include <juce_gui_basics/juce_gui_basics.h>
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
    using Match = PostAppMatch::Result;
    using VolumeNote = PostAppSnapshot::DirectVolume;
    enum class Job { none, listing, capturing };
    struct Pick { std::atomic<int> item { -1 }; };

public:
    PostAppWinProductOwner (RefOutput& destination, std::function<double()> currentRate)
        : route (destination), rate (std::move (currentRate))
    {
        try { recovery = std::thread (recoverWinAppVolume); }
        catch (...) {} // no worker: leave any pending journal for the next admission
    }
    ~PostAppWinProductOwner() override
    {
        pick.reset();
        cancel.store (true);
        route.select (false);
        if (worker.joinable()) worker.join();
        if (recovery.joinable()) recovery.join();
        route.stop();
        route.releaseMatchInputQuiescent();
    }
    // A direct in-process service, not a claim about a Mac helper signature.
    // The OS, exact process and first audio block are independently admitted.
    bool authenticatedProduct() const noexcept override { return static_cast<bool> (rate); }

    Request request (PostAppAction action) noexcept override
    {
        if (action == PostAppAction::choose) return beginChoice();
        if (action == PostAppAction::start) return Request::busy; // sole start follows the picker
        const auto result = commands.request (action, epoch, PostHelperBundleAdmission::verified);
        if (result.result == Request::accepted)
        {
            if (result.effect.phase == Phase::retiring) retire();
            else applySelection();
        }
        return result.result;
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
            }
        }
        return state;
    }

    void observeHost (PostAppHostFacts facts) noexcept override
    {
        host = facts;
        commands.observeReturnProof (host.aEpoch, host.aCallback, host.hostCallback, host.hostLive);
        try { advance(); }
        catch (...) { fail (Event::launchFailed); }
    }

private:
    RefOutput& route;
    const std::function<double()> rate;
    Commands commands;
    PostAppHostFacts host {};
    std::uint64_t epoch {};
    Job job = Job::none;
    std::thread worker, recovery;
    std::atomic<bool> cancel { false }, finished { false }, primed { false }, admitted { false };
    std::atomic<Match> measured { Match::pending };
    std::atomic<VolumeNote> volumeNote { VolumeNote::none };
    bool retiring = false;
    std::shared_ptr<Pick> pick;
    std::vector<WinAppSource> sources;
    WinAppSource selected;
    std::uint32_t sampleRate {};
    Commands::SourceEvidence proof {};
    WinCaptureEnd ending = WinCaptureEnd::unavailable;
    std::unique_ptr<PostAppMatch> comparison; // capture worker only, never reset by listenA/listenApp

    void retire() noexcept
    {
        pick.reset();             // a delayed result can no longer name a source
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

    Request beginChoice() noexcept
    {
        if (retiring || job != Job::none || pick) return Request::busy;
        if (epoch == UINT32_MAX || ! authenticatedProduct()) return Request::unavailable;
        const auto d = commands.request (PostAppAction::choose, epoch + 1, PostHelperBundleAdmission::verified);
        if (d.result != Request::accepted) return d.result;
        ++epoch;
        volumeNote.store (VolumeNote::none);
        cancel.store (false);
        finished.store (false);
        sources.clear();
        try
        {
            worker = std::thread ([this]
            {
                try
                {
                    // A first choice must not race recovery for the same session.
                    if (recovery.joinable()) recovery.join();
                    if (! cancel.load()) sources = winActiveAppSources();
                }
                catch (...) { sources.clear(); }
                finished.store (true, std::memory_order_release);
            });
            job = Job::listing;
        }
        catch (...) { fail (Event::launchFailed); return Request::unavailable; }
        return Request::accepted;
    }

    void showChoice()
    {
        if (sources.empty()) { fail (Event::noSignal); return; }
        if (commands.observe (epoch, Event::helloVerified).effect.phase != Phase::choosing)
            return fail (Event::ownerLost);
        juce::PopupMenu menu;
        int n = 0;
        for (const auto& source : sources)
        {
            const auto image = postAppIcon (source.pid, 20);
            if (image.isValid()) menu.addItem (++n, source.name, true, false, image);
            else menu.addItem (++n, source.name);
        }
        pick = std::make_shared<Pick>();
        std::weak_ptr<Pick> ticket = pick;
        menu.showMenuAsync (juce::PopupMenu::Options(), [ticket] (int result)
        {
            if (auto current = ticket.lock()) current->item.store (result);
        });
    }

    void acceptChoice (int choice)
    {
        pick.reset();
        if (choice <= 0 || static_cast<size_t> (choice) > sources.size())
        {
            (void) commands.observeChoiceCancelled (epoch);
            return retire();
        }
        selected = sources[static_cast<size_t> (choice - 1)];
        sources.clear();
        if (! winCurrentSource (selected)) return fail (Event::sourceClosed);
        proof = { static_cast<int> (selected.pid), selected.birth100ns / 10000000u,
                  static_cast<std::uint32_t> ((selected.birth100ns % 10000000u) / 10u), true, true };
        if (commands.observeChoice (epoch, proof).effect.phase != Phase::ready)
            return fail (Event::ownerLost);
        const auto hz = rate();
        if (hz != 44100.0 && hz != 48000.0 && hz != 96000.0)
            return fail (Event::launchFailed);
        sampleRate = static_cast<std::uint32_t> (hz);
        if (commands.request (PostAppAction::start, epoch, PostHelperBundleAdmission::verified)
                .effect.phase != Phase::preparing) return fail (Event::launchFailed);
        primed.store (false);
        admitted.store (false);
        measured.store (Match::pending);
        finished.store (false);
        ending = WinCaptureEnd::unavailable;
        worker = std::thread ([this]
        {
            try { ending = runWinAppCapture (selected, sampleRate, epoch, route, cancel, *this); }
            catch (...) { ending = WinCaptureEnd::unavailable; }
            comparison.reset();
            finished.store (true, std::memory_order_release);
        });
        job = Job::capturing;
    }

    void directVolume (VolumeNote note) noexcept override { volumeNote.store (note, std::memory_order_release); }

    // WASAPI thread: no JUCE popup, processor access, command or lifetime change.
    bool service (bool hasFirstPacket) noexcept override
    {
        if (cancel.load()) return false;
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
        switch (measured.load())
        {
            case Match::insufficientHeadroom: return fail (Event::matchLimited);
            case Match::noSignal: return fail (Event::noSignal);
            case Match::expired: return fail (Event::timedOut);
            default: break;
        }
        if (ending == WinCaptureEnd::timeout) return fail (Event::timedOut);
        using Ending = Commands::CaptureEnding;
        const auto reason = ending == WinCaptureEnd::denied ? Ending::permissionDenied
                          : ending == WinCaptureEnd::sourceExited ? Ending::sourceExited
                                                                  : Ending::stoppedOrUnknown;
        (void) commands.observeCaptureEnded (epoch, proof, reason);
        retire();
    }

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
                completeCapture();
            }
        }
        if (retiring)
        {
            if (job != Job::none || ! route.readerFenced()) return;
            route.releaseMatchInputQuiescent();
            sources.clear();
            selected = {};
            proof = {};
            retiring = false;
            if (commands.observe (epoch, Event::quiescent).verifyForChange)
                (void) beginChoice();
            return;
        }
        if (pick)
        {
            const auto picked = pick->item.load();
            if (picked >= 0) acceptChoice (picked);
            return;
        }
        if (job != Job::capturing || ! primed.load (std::memory_order_acquire)) return;
        if (rate() != sampleRate) return fail (Event::ownerLost);
        if (! route.productFrameAccepted (epoch)) return; // worker will report the exact ending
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
