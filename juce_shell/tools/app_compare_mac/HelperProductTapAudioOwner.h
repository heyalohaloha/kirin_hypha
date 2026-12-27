#pragma once
#include "TapShutdown.h"

#include "HelperCaptureQueue.h"
#include "HelperProductAudioSender.h"
#include "HelperProductControlLifetime.h"
#include "../../src/app_compare/PostHelperNativeReady.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <sys/socket.h>
#include <unistd.h>
#include <limits>

namespace hypha::app_compare::mac
{
// Supplied by the native owner, never by the host request or by incoming PCM.
// Availability means the provider exists; no positive admission is implied.
class ProductNativeAdmissionSource
{
public:
    struct Admission
    {
        std::uint64_t epoch = 0;
        Format format {};
        std::uint32_t formatGeneration = 0, clockDomain = 0;
    };
    virtual ~ProductNativeAdmissionSource() = default;
    virtual bool available() const noexcept = 0;
    virtual Admission currentPermission(std::uint64_t epoch) const noexcept = 0;
};

#if defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
// Implemented by the explicitly linked product target only. No weak or
// test fallback is allowed to advertise a current OS permission source.
std::unique_ptr<ProductNativeAdmissionSource> makeVerifiedProductNativeAdmission() noexcept;
#endif

class HelperProductTapAudioOwner final : public ProductNativeAudioOwner
{
    // Enough to drain a stalled turn quickly without holding AppKit in one.
    static constexpr auto catchUpFrames = 16u;
public:
    explicit HelperProductTapAudioOwner(ProductNativeAdmissionSource& source) : admission(source) {}
    ~HelperProductTapAudioOwner() override { retire(epoch); }
    bool productEntryAvailable() const noexcept override { return admission.available(); }
    bool readyToTry(std::uint64_t generation) const noexcept override
    {
        return epoch == 0 && productEntryAvailable() && generation != 0
            && generation <= std::numeric_limits<std::uint32_t>::max();
    }

    bool begin(PickerChosenSource&& choice, PostHelperHello offer, int endpoint, int peer) noexcept override
    {
        if (! readyToTry(offer.epoch) || ! choice.hasSelection() || peer != ::getppid()
            || ! HelperLive::validEndpoint(endpoint, peer))
            return false;
        const auto approved = admission.currentPermission(offer.epoch);
        mach_timebase_info_data_t timebase {};
        if (approved.epoch != offer.epoch || ! supported(approved.format)
            || ! approved.formatGeneration || ! approved.clockDomain
            || mach_timebase_info(&timebase) != KERN_SUCCESS || ! timebase.denom
            || ! queue.prepare())
            return refuse(endpoint, offer, NativeRefusal::captureUnavailable);
        expected = approved;
        fd = endpoint;
        parent = peer;
        epoch = offer.epoch;
        encoder.emplace(offer, approved.format, static_cast<std::uint32_t>(epoch),
            approved.formatGeneration, approved.clockDomain, timebase.numer, timebase.denom);
        callbackEpoch.store(epoch, std::memory_order_release);
        const auto result = tap.startProduct(std::move(choice), epoch, &capture, &invalidate, this);
        if (result != StartResult::started)
        {
            retire(epoch);
            const auto reason = result == StartResult::permissionDenied ? NativeRefusal::permission
                : (result == StartResult::targetUnavailable || result == StartResult::captureUnavailable) ? NativeRefusal::captureUnavailable
                                                          : NativeRefusal::startFailure;
            return refuse(endpoint, offer, reason);
        }
        if (! writePostHelperNativeReady(nativeReady.data(), nativeReady.size(), offer,
                {approved.format.rate, approved.formatGeneration, approved.clockDomain, approved.format.channels}))
        {
            retire(epoch);
            return false;
        }
        return true;
    }

    bool service(std::uint64_t generation) noexcept override
    {
        if (epoch == 0 || epoch != generation || ! encoder || ::getppid() != parent
            || ! HelperLive::validEndpoint(fd, parent)
            || callbackEpoch.load(std::memory_order_acquire) != epoch)
            return false;
        const bool authorized = currentPermissionMatches();
        if (! tap.service(authorized))
            return false;

        const bool receiptHalfSent = nativeReadySent != 0 && nativeReadySent != nativeReady.size();
        if (! alive.service(fd, ! receiptHalfSent && ! writer.midFrame(), std::chrono::steady_clock::now()))
            return false;
        if (alive.partial()) return true; // finish the mark before anything else

        if (nativeReadySent != nativeReady.size())
        {
            // A started native object alone is not consent or a current block.
            // Finish the private receipt before writing even a byte of PCM.
            if (! queue.hasCaptured()) return true;
            if (! currentPermissionMatches()
                || callbackEpoch.load(std::memory_order_acquire) != epoch)
                return false;
            const auto now = std::chrono::steady_clock::now();
            if (nativeReadyDeadline == std::chrono::steady_clock::time_point {})
                nativeReadyDeadline = now + std::chrono::milliseconds(250);
            if (now >= nativeReadyDeadline) return false;
            const auto sent = ::send(fd, nativeReady.data() + nativeReadySent,
                                     nativeReady.size() - nativeReadySent, MSG_DONTWAIT);
            if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
                return true;
            if (sent <= 0) return false;
            nativeReadySent += static_cast<std::size_t>(sent);
            if (nativeReadySent != nativeReady.size()) return true;
        }

        // One AppKit turn can span multiple HAL periods. Bound catch-up
        // and recheck authorization on every send, including partial frames.
        for (unsigned turn = 0; turn < catchUpFrames; ++turn)
        {
            if (! sendOne(authorized)) return false;
            if (encoder->size() || queue.front() == nullptr) break;
        }
        return true;
    }

private:
    bool sendOne(bool authorized) noexcept
    {
        const auto* item = encoder->size() ? nullptr : queue.front();
        if (item != nullptr)
        {
            const auto result = encoder->frame(epoch, authorized,
                {item->format, item->pcm.data(), item->frames, item->ticks, epoch});
            queue.pop();
            if (! result)
                return false;
        }
        if (callbackEpoch.load(std::memory_order_acquire) != epoch)
            return false;
        if (! encoder->size())
            return true;
        // Encoding may outlive the independent native grant. Sample it again
        // before sending, including on a partial write from a previous turn.
        // A lost grant does not flush an already encoded frame.
        const bool authorizedAtSend = currentPermissionMatches();
        if (! authorizedAtSend)
            return false;
        return writer.send(fd, parent, *encoder, authorizedAtSend) != ProductAudioFrameWriter::Result::retired;
    }

public:
    void retire(std::uint64_t generation) noexcept override
    {
        if (epoch == 0 || epoch != generation || retired)
            return;
        retired = true;
        callbackEpoch.store(0, std::memory_order_release);
        // Fences the callback before clearing the reusable slots. If macOS
        // cannot confirm that, leave at once: the process takes the sound,
        // the callback and the private device with it.
        requireTapFence(tap.stop());
        queue.clearQuiescent();
        encoder.reset();
        fd = parent = -1;
        // One control lifetime per receiver: do not reuse the writer or epoch.
    }

private:
    static bool refuse(int endpoint, PostHelperHello offer, NativeRefusal reason) noexcept
    {
        NativeReceipt frame {};
        if (writeNativeRefusal(frame, offer, reason))
            (void) exchangePostHelperHelloBytes(endpoint, frame, false,
                std::chrono::steady_clock::now() + std::chrono::milliseconds(250));
        return false;
    }

    bool currentPermissionMatches() const noexcept
    {
        if (! admission.available())
            return false;
        const auto current = admission.currentPermission(epoch);
        return current.epoch == epoch && sameFormat(current.format, expected.format)
            && current.formatGeneration == expected.formatGeneration && current.clockDomain == expected.clockDomain;
    }

    static constexpr bool sameFormat(Format a, Format b) noexcept
    { return a.rate == b.rate && a.channels == b.channels; }

    static bool capture(void* context, const TapBlock& block) noexcept
    {
        auto& self = *static_cast<HelperProductTapAudioOwner*>(context);
        if (self.callbackEpoch.load(std::memory_order_acquire) != block.generation
            || block.generation == 0 || ! block.interleaved || ! block.captureHostTicks
            || ! sameFormat(block.format, self.expected.format) || ! block.frames
            || block.frames > wire::maxFrames
            || ! self.queue.push(block.format, block.interleaved, block.frames, block.captureHostTicks))
        {
            invalidate(context, block.generation);
            return false;
        }
        return true;
    }

    static void invalidate(void* context, std::uint64_t generation) noexcept
    {
        auto& active = static_cast<HelperProductTapAudioOwner*>(context)->callbackEpoch;
        active.compare_exchange_strong(generation, 0, std::memory_order_acq_rel);
    }

    ProductNativeAdmissionSource& admission;
    std::array<std::uint8_t, postHelperNativeReadyBytes> nativeReady {};
    std::size_t nativeReadySent = 0;
    std::chrono::steady_clock::time_point nativeReadyDeadline {};

    ProductNativeAdmissionSource::Admission expected {};
    HelperCaptureQueue<> queue;
    std::atomic<std::uint64_t> callbackEpoch {0};
    std::optional<ProductAudioFrameEncoder> encoder;
    ProductAudioFrameWriter writer;
    ProductAliveMark alive;
    SelectedProcessTap tap;
    std::uint64_t epoch = 0;
    int fd = -1, parent = -1;
    bool retired = false;
};
}
