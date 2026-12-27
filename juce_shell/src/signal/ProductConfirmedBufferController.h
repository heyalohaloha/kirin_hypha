// Included once by ProductController.cpp. Message thread only; nothing here
// runs in processBlock. The POST module's book binds the user's choice to the
// current preparation of PRE and POST (see ConfirmedDeviceBuffer.h).
static_assert (sizeof (hypha::signal_product::confirmed_buffer::Request::project)
               == sizeof (hypha::signal_product::EndpointIdentity::project));
static_assert (sizeof (hypha::signal_product::confirmed_buffer::Request::instance)
               == sizeof (hypha::signal_product::EndpointIdentity::instance));
static_assert (sizeof (hypha::signal_product::confirmed_buffer::Request::executable)
               == sizeof (hypha::signal_product::HostEvidence::executable));
#if ! KIRIN_HYPHA_PRE_DISPLAY
// Rust (measure_product_capture.rs): a row of the shipped APPROVED_FAMILIES
// opens this one host and wrapper. Gates the offer only; never an admission.
extern "C" std::uint8_t kirin_hypha_product_family_open_v1 (const std::uint8_t*, std::uint32_t) noexcept;
extern "C" std::uint8_t kirin_hypha_product_family_copy_state_v1 (const std::uint8_t*, std::uint32_t) noexcept;
#endif
namespace
{
#if JUCE_WINDOWS
constexpr bool confirmedOnWindows = true;
#else
constexpr bool confirmedOnWindows = false;
#endif
}

bool KirinHyphaProcessorBase::stoppedFamilyMissingForCopy() const noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
    using namespace hypha::signal_product;
    const auto mode = measureModePreference();
    if (role != Role::Post || ! messageThread() || (mode != 0 && mode != 2) || ! productHost.complete()) return false;
    HostEvidence h {};
    h.wrapper = productWrapperCode();
    // AU hosting-service labels are not authoritative DAW names.
    if (h.wrapper == 1 && auHelperName (productHost.name)) return false;
    if (! put (h.os, productHost.osBuild) || ! put (h.arch, productHost.processArchitecture)
        || ! put (h.executable, productHost.name) || ! put (h.version, productHost.exactVersion)) return false;
    return kirin_hypha_product_family_copy_state_v1 (reinterpret_cast<const std::uint8_t*> (&h),
        static_cast<std::uint32_t> (sizeof (h))) == 2;
   #else
    return false;
   #endif
}

bool KirinHyphaProcessorBase::confirmedBufferRequest (hypha::signal_product::confirmed_buffer::Request& r,
    const hypha::signal_product::HostEvidence& h, hypha::signal_product::EndpointIdentity& e) noexcept
{
    using namespace hypha::signal_product;
    // Eligibility first: a host with its own readback never reaches the book
    // or an extra identity read (Logic AU, REAPER VST3, Mac Pro Tools).
    if (! messageThread() || ! complete (h.executable) || ! e.process || ! h.prepare || ! h.rate
        || ! confirmed_buffer::eligible (h.wrapper, h.executable, confirmedOnWindows)) return false;
    if (! complete (e.project) || ! complete (e.instance))
    {
        const juce::ScopedTryLock guard (handleLock);
        // A measuring thread may hold this for a moment. The confirmation is still
        // there: read it on the next tick instead of ending a long measurement.
        if (! guard.isLocked()) { signalReadBusy = true; return false; }
        if (! hyphaHandle || ! readSignalIdentity (hyphaHandle, e.project, e.instance, signalReadBusy)) return false;
    }
    if (! complete (e.project) || ! complete (e.instance)) return false;
    std::memcpy (r.project, e.project, sizeof (r.project));
    std::memcpy (r.instance, e.instance, sizeof (r.instance));
    std::memcpy (r.executable, h.executable, sizeof (r.executable));
    r.prepare = h.prepare;
    r.rate = h.rate;
    r.pid = e.process;
    r.wrapper = h.wrapper;
    r.post = role == Role::Post ? 1 : 0;
    r.windows = confirmedOnWindows ? 1 : 0;
    r.now = hypha::live_compare::callbackWallNanos();
    return true;
}

std::uint32_t KirinHyphaProcessorBase::confirmedDeviceBuffer (const hypha::signal_product::HostEvidence& h,
    hypha::signal_product::EndpointIdentity& e, std::uint64_t& identity) noexcept
{
    identity = 0;
    hypha::signal_product::confirmed_buffer::Request r {};
    if (! confirmedBufferRequest (r, h, e)) return 0;
    return signalMeasureCallback.confirmedBuffer (hypha::signal_product::confirmed_buffer::opRead, r, identity);
}

namespace
{
// Whether the passive stopped observation and identity can name this host now.
bool currentConfirmedHost (const hypha::signal_product::PassiveObservation& passive,
                           const hypha::host_identity::MeasureIdentity& host,
                           hypha::signal_product::HostEvidence& h, hypha::signal_product::EndpointIdentity& e) noexcept
{
    using namespace hypha::signal_product;
    if (! host.complete() || ! passive.read (h, hypha::live_compare::callbackWallNanos())
        || ! put (h.executable, host.name)) return false;
   #if JUCE_WINDOWS
    e.process = static_cast<std::uint32_t> (_getpid());
   #else
    e.process = static_cast<std::uint32_t> (getpid());
   #endif
    return true;
}
}

KirinHyphaProcessorBase::DeviceBufferMenu KirinHyphaProcessorBase::deviceBufferMenu() noexcept
{
    DeviceBufferMenu out {};
   #if ! KIRIN_HYPHA_PRE_DISPLAY // POST only: PRE neither shows nor links the offer
    using hypha::signal_product::put;
    if (role != Role::Post || ! messageThread() || ! productHost.complete()) return out;
    out.remembered = rememberedDeviceBuffer.load();
    out.eligible = hypha::signal_product::confirmed_buffer::eligible (
        productWrapperCode(), productHost.name.toRawUTF8(), confirmedOnWindows);
    hypha::signal_product::HostEvidence h {};
    hypha::signal_product::EndpointIdentity e {};
    std::uint64_t identity {};
    // Offer only while the host is observable and the supervisor's U07 row
    // opens this family and wrapper; without a row the menu stays hidden.
    out.eligible = out.eligible && currentConfirmedHost (signalMeasureCallback.passiveBlocks, productHost, h, e)
                && put (h.os, productHost.osBuild) && put (h.arch, productHost.processArchitecture)
                && put (h.version, productHost.exactVersion)
                && kirin_hypha_product_family_open_v1 (reinterpret_cast<const std::uint8_t*> (&h),
                                                       static_cast<std::uint32_t> (sizeof (h))) == 1;
    out.eligible = out.eligible && h.clockEpoch && confirmedBufferRequest (out.scope.request, h, e);
    if (out.eligible)
    {
        out.scope.clockEpoch = h.clockEpoch;
        out.delivered = h.frames;
        out.offered = hypha::signal_product::confirmed_buffer::arriving (h.frames);
        // A value being asked about stays offered, so choosing it again still works.
        if (bufferDoubt.delivered != 0 && bufferDoubt.prepare == h.prepare)
            hypha::signal_product::confirmed_buffer::offer (out.offered, bufferDoubt.frames);
        out.confirmed = signalMeasureCallback.confirmedBuffer (hypha::signal_product::confirmed_buffer::opRead,
                                                               out.scope.request, identity);
    }
   #endif
    return out;
}

bool KirinHyphaProcessorBase::confirmDeviceBuffer (std::uint32_t frames, const DeviceBufferMenu& offer) noexcept
{
    using namespace hypha::signal_product;
    const auto open = std::exchange (bufferDoubt, {});
    if (role != Role::Post || ! messageThread() || ! offer.eligible
        || ! confirmed_buffer::accepts (offer.offered, frames)) return false;
    HostEvidence h {};
    const auto now = hypha::live_compare::callbackWallNanos();
    // The last observed preparation, fresh or not: see stillOffered.
    (void) signalMeasureCallback.passiveBlocks.read (h, now);
    if (! confirmed_buffer::stillOffered (offer.scope, h.prepare, h.rate, h.wrapper)) return false;
    bufferDoubt = open;
    const auto& shown = offer.scope.request;
    if (bufferDoubt.asks (frames, h.frames, h.prepare, confirmed_buffer::deliversLarger (
            shown.wrapper, shown.executable, shown.windows != 0, h.frames))) return false;
    auto r = offer.scope.request;
    r.now = now;
    r.frames = frames;
    r.offered = offer.offered;
    Word unused {};
    if (signalMeasureCallback.confirmedBuffer (confirmed_buffer::opConfirm, r, unused) != frames) return false;
    rememberedDeviceBuffer.store (frames);
    return true;
}
