#pragma once

#include "HelperProductEntry.h"
#include "TapWireAdapter.h"

namespace hypha::app_compare::mac
{
// This writer receives an already approved, explicitly selected source's
// in-memory block. It never requests capture and cannot grant permission.
class ProductAudioFrameEncoder final
{
public:
    static constexpr auto prefixBytes = sizeof(std::uint32_t);
    static constexpr auto capacity = prefixBytes + TapWireAdapter::maxPacketBytes;

    ProductAudioFrameEncoder(PostHelperHello control, Format format,
                             std::uint32_t audioGeneration, std::uint32_t formatGeneration,
                             std::uint32_t clockDomain, std::uint32_t tickNumerator,
                             std::uint32_t tickDenominator) noexcept
        : epoch(control.epoch), approvedFormat(format)
    {
        valid = control.kind == PostHelperHelloKind::offer && allowedPostHelperHello(control)
            && supported(format) && audioGeneration != 0 && formatGeneration != 0
            && clockDomain != 0 && tickNumerator != 0 && tickDenominator != 0;
        adapter.identity = {control.challengeLow, control.challengeHigh, audioGeneration, formatGeneration};
        adapter.clockDomain = clockDomain;
        adapter.tickNumerator = tickNumerator;
        adapter.tickDenominator = tickDenominator;
    }
    ProductAudioFrameEncoder(const ProductAudioFrameEncoder&) = delete;
    ProductAudioFrameEncoder& operator=(const ProductAudioFrameEncoder&) = delete;
    ~ProductAudioFrameEncoder() { clear(); }

    std::size_t frame(std::uint64_t currentEpoch, bool capturePermittedNow, const TapBlock& block) noexcept
    {
        // Revocation or epoch loss takes precedence over backpressure.
        // A queued frame from the retired source must not survive to send().
        if (! valid || currentEpoch != epoch || ! capturePermittedNow
            || block.format.rate != approvedFormat.rate || block.format.channels != approvedFormat.channels)
        {
            clear();
            return 0;
        }
        if (frameBytes != 0)
            return 0;
        const auto bytes = adapter.encode(block, buffer.data() + prefixBytes, buffer.size() - prefixBytes);
        if (! bytes)
        {
            clear();
            return 0;
        }
        wire::store32(buffer.data(), static_cast<std::uint32_t>(bytes));
        frameBytes = prefixBytes + bytes;
        return frameBytes;
    }

    const std::uint8_t* data() const noexcept { return buffer.data(); }
    std::size_t size() const noexcept { return frameBytes; }
    void clear() noexcept
    {
        clearBytes();
        valid = false;
    }

private:
    friend class ProductAudioFrameWriter;
    void consumed() noexcept { clearBytes(); }
    void clearBytes() noexcept
    {
        volatile std::uint8_t* bytes = buffer.data();
        for (std::size_t i = 0; i < frameBytes; ++i)
            bytes[i] = 0;
        frameBytes = 0;
    }

    const std::uint64_t epoch;
    const Format approvedFormat;
    bool valid = false;
    TapWireAdapter adapter;
    std::array<std::uint8_t, capacity> buffer {};
    std::size_t frameBytes = 0;
};

// Four zero bytes between frames: this process is still turning, even while the
// selected app is quiet. The receiver ends a helper whose marks stop.
class ProductAliveMark final
{
public:
    static constexpr auto interval = std::chrono::milliseconds(250);
    bool partial() const noexcept { return left != 0; }
    // false: the channel is gone. A mark that did not fit is tried again later.
    bool service(int fd, bool betweenFrames, std::chrono::steady_clock::time_point now) noexcept
    {
        if (! left && (! betweenFrames || now < next)) return true;
        const std::array<std::uint8_t, 4> zero {};
        const auto size = left ? left : zero.size();
        const auto count = ::send(fd, zero.data(), size, MSG_DONTWAIT);
        if (count < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        left = size - static_cast<std::size_t>(count);
        if (! left) next = now + interval;
        return true;
    }

private:
    std::size_t left = 0;
    std::chrono::steady_clock::time_point next {};
};

// Separate worker write: at most four nonblocking chunks per turn, and the
// same inherited endpoint for a complete frame. No mixing of partial frames.
class ProductAudioFrameWriter final
{
public:
    enum class Result { pending, transferred, retired };
    bool midFrame() const noexcept { return offset != 0; }
    Result send(int fd, pid_t parent, ProductAudioFrameEncoder& encoder,
                bool capturePermittedNow) noexcept
    {
        using Clock = std::chrono::steady_clock;
        if (retired || ! capturePermittedNow || parent <= 1 || ::getppid() != parent
            || ! HelperLive::validEndpoint(fd, parent)
            || encoder.size() == 0)
            return retire(encoder);
        if (offset == 0)
        {
            if (frameSize == 0)
            {
                frameSize = encoder.size();
                owner = &encoder;
                endpoint = fd;
                deadline = Clock::now() + std::chrono::milliseconds(700); // within the receiver's 750 ms lease
            }
        }
        if (owner != &encoder || endpoint != fd || encoder.size() != frameSize || offset >= frameSize)
            return retire(encoder);

        for (int attempt = 0; attempt < 4; ++attempt)
        {
            if (Clock::now() >= deadline)
                return retire(encoder);
            const auto count = ::send(fd, encoder.data() + offset, frameSize - offset, MSG_DONTWAIT);
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return Result::pending;
            if (count <= 0) return retire(encoder);
            offset += static_cast<std::size_t>(count);
            if (offset == frameSize)
            {
                encoder.consumed();
                reset();
                return Result::transferred;
            }
        }
        return Result::pending;
    }

private:
    // A partial transfer may have reached the peer. Retry after retirement
    // requires a new private session, never a new frame on this writer.
    bool retired = false;
    std::size_t offset = 0, frameSize = 0;
    ProductAudioFrameEncoder* owner = nullptr;
    int endpoint = -1;
    std::chrono::steady_clock::time_point deadline {};
    void reset() noexcept
    {
        offset = frameSize = 0;
        owner = nullptr;
        endpoint = -1;
    }
    Result retire(ProductAudioFrameEncoder& encoder) noexcept
    {
        encoder.clear();
        reset();
        retired = true;
        return Result::retired;
    }
};
}
