#pragma once

#include "HelperProductChooserOwner.h"
#include "HelperProductCloseReceiver.h"

namespace hypha::app_compare::mac
{
// The runtime driver owns Core Audio independently of AppKit selections.
// Failure, denial, stale evidence or loss of the selected process must return
// false; absence of a driver must not be replaced by an always-allowed stub.
class ProductNativeAudioOwner
{
public:
    virtual ~ProductNativeAudioOwner() = default;
    virtual bool productEntryAvailable() const noexcept = 0;
    virtual bool readyToTry(std::uint64_t epoch) const noexcept = 0;
    virtual bool begin(PickerChosenSource&&, PostHelperHello, int fd, int peer) noexcept = 0;
    virtual bool service(std::uint64_t epoch) noexcept = 0;
    virtual void retire(std::uint64_t epoch) noexcept = 0;
};

// One serialized control owner for this authenticated fd: the chooser reads
// before Start; only the close pump reads after the one-shot grant is taken.
// No capture or readiness evidence is inferred from the private hello.
class HelperProductControlLifetime final
{
public:
    enum class Phase { notShown, choosing, capturing, ended };
    HelperProductControlLifetime(int fdIn, int peerIn, PostHelperHello offerIn,
                                 ProductNativeAudioOwner& nativeOwner)
        : fd(fdIn), peer(peerIn), offer(offerIn), chooser(fd, peer, offer),
          closePump(fd, peer, offer), native(nativeOwner) {}
    HelperProductControlLifetime(const HelperProductControlLifetime&) = delete;
    HelperProductControlLifetime& operator=(const HelperProductControlLifetime&) = delete;
    ~HelperProductControlLifetime() { stop(); }

    bool show(NSWindow* window, bool explicitChoose)
    {
        if (state != Phase::notShown || ! [NSThread isMainThread] || ! endpointCurrent()
            || ! native.readyToTry(offer.epoch) || ! chooser.present(window, explicitChoose))
            return false;
        state = Phase::choosing;
        return true;
    }

    bool reportPickerShown(bool visible) noexcept { return state==Phase::choosing && visible && endpointCurrent() && chooser.reportShown(); }

    bool selectionReported() const noexcept { return chooser.selectionReported(); }

    Phase service() noexcept
    {
        if (state == Phase::ended || state == Phase::notShown)
            return state;
        if (! endpointCurrent())
            return stop();
        if (state == Phase::choosing)
        {
            using Choice = HelperProductChooserOwner::Result;
            const auto receipt = chooser.poll();
            if (receipt == Choice::retired || receipt == Choice::closeRequested)
                return stop();
            if (receipt != Choice::ready)
                return state;
            auto grant = chooser.takeStartGrant();
            if (! grant.hasSelection() || ! endpointCurrent() || ! native.readyToTry(offer.epoch))
                return stop();
            startAttempted = true; // even a driver which partially starts is retired
            if (! native.begin(std::move(grant), offer, fd, peer))
                return stop();
            state = Phase::capturing; // driver running, not evidence of E output
            return state;
        }

        using Close = ProductControlClosePump::Result;
        const auto control = closePump.pollOnce();
        if (control == Close::lost || control == Close::closeRequested
            || ! native.service(offer.epoch))
            return stop();
        return state;
    }

    Phase stop() noexcept
    {
        if (state == Phase::ended)
            return state;
        state = Phase::ended;
        chooser.retire();
        if (startAttempted)
        {
            startAttempted = false;
            native.retire(offer.epoch);
        }
        return state;
    }

private:
    bool endpointCurrent() const noexcept
    {
        return peer > 1 && ::getppid() == peer && HelperLive::validEndpoint(fd, peer)
            && offer.epoch != 0 && offer.kind == PostHelperHelloKind::offer
            && allowedPostHelperHello(offer);
    }

    const int fd, peer;
    const PostHelperHello offer;
    HelperProductChooserOwner chooser;
    ProductControlClosePump closePump;
    ProductNativeAudioOwner& native;
    Phase state = Phase::notShown;
    bool startAttempted = false;
};
}
