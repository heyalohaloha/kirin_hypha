#include "SelectedProcessTap.h"
#include "TapShutdown.h"
#include <atomic>
#include <cmath>
#include <libproc.h>
#include <sys/proc_info.h>
#include <unistd.h>

#if defined(__APPLE__) && defined(__has_include) && __has_include(<CoreAudio/CATapDescription.h>) \
    && __has_include(<CoreAudio/AudioHardwareTapping.h>)
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/CATapDescription.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <Foundation/Foundation.h>
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140200
#define HYPHA_SAB_PROCESS_TAP 1
#endif
#endif
#ifndef HYPHA_SAB_PROCESS_TAP
#define HYPHA_SAB_PROCESS_TAP 0
#endif
#if HYPHA_SAB_PROCESS_TAP
#include "SelectedProcessFamilyNative.h"
#include <chrono>
#endif

namespace hypha::app_compare::mac
{
ProcessIdentity identifyProcess(int pid, int requiredParentPid) noexcept
{
    if (pid <= 0 || pid == getpid())
        return {};
    proc_bsdinfo info{};
    if (proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != sizeof(info)
        || info.pbi_uid != geteuid() || info.pbi_start_tvsec == 0
        || (requiredParentPid > 0 && info.pbi_ppid != static_cast<std::uint32_t>(requiredParentPid)))
        return {};
    return {pid, info.pbi_start_tvsec, static_cast<std::uint32_t>(info.pbi_start_tvusec), info.pbi_ppid};
}

#if HYPHA_SAB_PROCESS_TAP
static constexpr AudioObjectPropertyAddress tapFormat{kAudioTapPropertyFormat,
    kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
static constexpr AudioObjectPropertyAddress defaultOutput{kAudioHardwarePropertyDefaultOutputDevice,
    kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
#endif

static bool sameProcess(ProcessIdentity selected, int productHost = 0) noexcept
{
    const auto actual = identifyProcess(selected.pid);
    if (productHost == 0)
        return sameOwnedProcess(selected, actual);
    // Keep the QA parent rule intact. Product selection admits an ordinary
    // launchd-owned app, but only while this helper's original DAW owns it.
    return productHost > 1 && getppid() == productHost && selected.pid > 1
        && selected.pid != productHost && selected.pid == actual.pid
        && selected.parentPid > 0 && selected.parentPid == actual.parentPid
        && selected.birthSeconds > 0 && selected.birthSeconds == actual.birthSeconds
        && selected.birthMicroseconds < 1'000'000
        && selected.birthMicroseconds == actual.birthMicroseconds;
}

struct SelectedProcessTap::Impl
{
    TapShutdown shutdown;
    ProcessIdentity selected{};
    std::uint64_t generation = 0;
    int productHost = 0;
    std::uint64_t lastStarted = 0;
    std::atomic<bool> valid{false};
    static_assert(std::atomic<bool>::is_always_lock_free);
    Format format{};
    BlockSink sink = nullptr;
    InvalidateSink invalidate = nullptr;
    void* context = nullptr;
#if HYPHA_SAB_PROCESS_TAP
    AudioObjectID tap = kAudioObjectUnknown;
    AudioObjectID device = kAudioObjectUnknown;
    AudioDeviceIOProcID proc = nullptr;
    id description = nil; // CATapDescription; its process list follows the picked app's family
    std::vector<std::uint32_t> members;
    std::chrono::steady_clock::time_point nextFamilyScan {};
    bool running = false;
    bool watchingTapFormat = false;
    bool watchingDefaultOutput = false;
    std::atomic<bool> environmentChanged{false};
    static OSStatus invalidateOnChange(AudioObjectID, UInt32, const AudioObjectPropertyAddress*,
                                       void* user) noexcept
    {
        auto& self = *static_cast<Impl*>(user);
        self.environmentChanged.store(true, std::memory_order_release);
        self.valid.store(false, std::memory_order_release);
        return noErr;
    }
    static OSStatus read(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* io,
                         const AudioTimeStamp* stamp, AudioBufferList*, const AudioTimeStamp*,
                         void* user) noexcept
    {
        auto& self = *static_cast<Impl*>(user);
        if (!self.valid.load(std::memory_order_acquire)
            || self.environmentChanged.load(std::memory_order_acquire))
            return noErr;
        if (!io || !supportedBufferLayout(self.format, false, io->mNumberBuffers) || !stamp
            || !(stamp->mFlags & kAudioTimeStampHostTimeValid))
        {
            self.valid.store(false, std::memory_order_release);
            return noErr;
        }
        const auto& buffer = io->mBuffers[0];
        const auto frames = framesForBytes(self.format, buffer.mDataByteSize);
        if (!buffer.mData || buffer.mNumberChannels != self.format.channels || !frames
            || !self.sink(self.context, {self.format, static_cast<const float*>(buffer.mData), frames,
                                        stamp->mHostTime, self.generation}))
            self.valid.store(false, std::memory_order_release);
        return noErr;
    }
#endif
};

SelectedProcessTap::SelectedProcessTap() : impl(std::make_unique<Impl>()) {}
SelectedProcessTap::~SelectedProcessTap() { requireTapFence(stop()); }

StartResult SelectedProcessTap::start(ProcessIdentity selected, bool explicitStart,
                                      std::uint64_t generation, BlockSink sink,
                                      InvalidateSink invalidate, void* context)
{
    return startImpl(selected, explicitStart, generation, 0, sink, invalidate, context);
}

StartResult SelectedProcessTap::startProduct(PickerChosenSource&& chosen,
    std::uint64_t currentOffer, BlockSink sink, InvalidateSink invalidate, void* context)
{
    const auto selected = chosen.selected;
    const auto epoch = chosen.epoch;
    const auto host = chosen.host;
    chosen.clear();
    if (epoch == 0 || epoch != currentOffer || host <= 1 || getppid() != host)
        return StartResult::explicitStartRequired;
    return startImpl(selected, true, epoch, host, sink, invalidate, context);
}

StartResult SelectedProcessTap::startImpl(ProcessIdentity selected, bool explicitStart,
    std::uint64_t generation, int productHost, BlockSink sink, InvalidateSink invalidate, void* context)
{
    if (!explicitStart || generation == 0 || generation <= impl->lastStarted)
        return StartResult::explicitStartRequired;
    if (!sameProcess(selected, productHost) || !sink || !invalidate)
        return StartResult::targetUnavailable;
    if (!stop()) return StartResult::captureUnavailable;
#if HYPHA_SAB_PROCESS_TAP
    if (@available(macOS 14.2, *))
    {
        auto& s = *impl;
        s.lastStarted = generation; // even a failed attempt needs a fresh explicit start
        // The product takes the picked app's whole family (Safari sounds from a WebKit process);
        // the launcher-owned QA entry stays on its one exact process.
        std::vector<std::uint32_t> members;
        if (productHost > 0)
        {
            const auto found = native_family::familyAudioObjects(selected, productHost);
            if (found) members = *found;
        }
        else
        {
            AudioObjectID process = kAudioObjectUnknown;
            const pid_t pid = selected.pid;
            const AudioObjectPropertyAddress lookup{kAudioHardwarePropertyTranslatePIDToProcessObject,
                kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
            UInt32 size = sizeof(process);
            if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &lookup, sizeof(pid), &pid,
                    &size, &process) == noErr && process != kAudioObjectUnknown)
                members = {process};
        }
        if (members.empty() || !sameProcess(selected, productHost))
            return StartResult::targetUnavailable;
        UInt32 bytes = 0;

        const auto failed = [this](OSStatus status = noErr) {
            stop();
            return status == kAudioDevicePermissionsError ? StartResult::permissionDenied
                                                          : StartResult::captureUnavailable;
        };
        CATapDescription* description = [[CATapDescription alloc] initStereoMixdownOfProcesses:native_family::objectNumbers(members)];
        description.privateTap = YES;
        description.exclusive = NO;
        // Only the exact, explicitly selected source may be tapped.
        // Never open an unmuted tap that could duplicate E. This affects only this
        // tap while running; it does not set any global or application mute setting.
        description.muteBehavior = CATapMutedWhenTapped;
        description.UUID = [NSUUID UUID];
        if (const auto status = AudioHardwareCreateProcessTap(description, &s.tap); status != noErr)
            return failed(status);

        AudioStreamBasicDescription asbd{};
        bytes = sizeof(asbd);
        if (AudioObjectGetPropertyData(s.tap, &tapFormat, 0, nullptr, &bytes, &asbd) != noErr
            || bytes != sizeof(asbd) || asbd.mFormatID != kAudioFormatLinearPCM
            || !(asbd.mFormatFlags & kAudioFormatFlagIsFloat)
            || (asbd.mFormatFlags & (kAudioFormatFlagIsNonInterleaved | kAudioFormatFlagIsBigEndian))
            || asbd.mBitsPerChannel != 32 || asbd.mFramesPerPacket != 1
            || !std::isfinite(asbd.mSampleRate)
            || (asbd.mSampleRate != 44100 && asbd.mSampleRate != 48000 && asbd.mSampleRate != 96000))
            return failed();
        s.format = {static_cast<std::uint32_t>(asbd.mSampleRate), asbd.mChannelsPerFrame};
        if (!supportedBufferLayout(s.format, (asbd.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0, 1)
            || asbd.mBytesPerFrame != s.format.channels * sizeof(float)
            || asbd.mBytesPerPacket != asbd.mBytesPerFrame)
            return failed();

        // No physical subdevice, default-output setter, or sample-rate setter.
        NSDictionary* aggregate = @{
            @kAudioAggregateDeviceNameKey: @"Hypha APP (private)",
            @kAudioAggregateDeviceUIDKey: [[NSUUID UUID] UUIDString],
            @kAudioAggregateDeviceIsPrivateKey: @YES,
            @kAudioAggregateDeviceTapAutoStartKey: @YES,
            @kAudioAggregateDeviceTapListKey: @[@{@kAudioSubTapUIDKey: description.UUID.UUIDString}]
        };
        const auto created = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)aggregate, &s.device);
        if (created != noErr)
            return failed(created);
        if (const auto status = AudioDeviceCreateIOProcID(s.device, &Impl::read, &s, &s.proc); status != noErr)
            return failed(status);
        if (!sameProcess(selected, productHost))
            return failed();

        s.selected = selected; s.generation = generation; s.productHost = productHost;
        s.description = description; s.members = members;
        s.nextFamilyScan = std::chrono::steady_clock::now();
        s.sink = sink; s.invalidate = invalidate; s.context = context;
        s.environmentChanged.store(false, std::memory_order_release);
        s.watchingTapFormat = AudioObjectAddPropertyListener(s.tap, &tapFormat,
            &Impl::invalidateOnChange, &s) == noErr;
        s.watchingDefaultOutput = AudioObjectAddPropertyListener(kAudioObjectSystemObject, &defaultOutput,
            &Impl::invalidateOnChange, &s) == noErr;
        if (!s.watchingTapFormat || !s.watchingDefaultOutput)
            return failed();

        // HAL starts only for the explicit command above. A callback before start returns
        // is intentionally dropped rather than announcing a valid audition.
        if (const auto status = AudioDeviceStart(s.device, s.proc); status != noErr)
            return failed(status);
        s.running = true;
        s.valid.store(true, std::memory_order_release);
        if (s.environmentChanged.load(std::memory_order_acquire) || !sameProcess(selected, productHost))
            return failed();
        return StartResult::started; // resource only; E audio is not acknowledged here
    }
#endif
    return StartResult::unsupported;
}

bool SelectedProcessTap::service(bool permissionStillKnown) noexcept
{
    if (!permissionStillKnown || !impl->valid.load(std::memory_order_acquire)
        || !sameProcess(impl->selected, impl->productHost))
    {
        stop();
        return false;
    }
#if HYPHA_SAB_PROCESS_TAP
    if (@available(macOS 14.2, *))
    {
        auto& s = *impl;
        const auto now = std::chrono::steady_clock::now();
        if (s.productHost > 0 && s.running && now >= s.nextFamilyScan)
        {
            // Processes of the picked app come and go. The tap follows them in place, never wider.
            s.nextFamilyScan = now + std::chrono::milliseconds(500);
            const auto found = native_family::familyAudioObjects(s.selected, s.productHost);
            const auto change = familyChange(true, found.has_value(), s.members,
                                             found ? *found : std::vector<std::uint32_t>{});
            if (change == FamilyChange::update)
            {
                CATapDescription* description = s.description;
                description.processes = native_family::objectNumbers(*found);
                const AudioObjectPropertyAddress property{kAudioTapPropertyDescription,
                    kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
                if (AudioObjectSetPropertyData(s.tap, &property, 0, nullptr,
                        sizeof(description), &description) == noErr)
                {
                    s.members = *found;
                    return true;
                }
            }
            if (change != FamilyChange::retain) { stop(); return false; }
        }
    }
#endif
    return true;
}

bool SelectedProcessTap::stop() noexcept
{
    auto& s = *impl;
    bool fenced = true;
    s.valid.store(false, std::memory_order_release);
    // Invalidate first; the sink must reject anything already in flight for this generation.
    if (s.generation && s.invalidate)
        s.invalidate(s.context, s.generation);
#if HYPHA_SAB_PROCESS_TAP
    if (@available(macOS 14.2, *))
    {
        if (s.running) (void) AudioDeviceStop(s.device, s.proc);
        if (s.watchingDefaultOutput)
            AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &defaultOutput, &Impl::invalidateOnChange, &s);
        if (s.watchingTapFormat)
            AudioObjectRemovePropertyListener(s.tap, &tapFormat, &Impl::invalidateOnChange, &s);
        s.watchingDefaultOutput = false;
        s.watchingTapFormat = false;
        // Destroying the proc is what proves no callback is left. Without it
        // the caller may not clear or free what the callback writes.
        fenced = s.shutdown.stop(s.proc != nullptr, [&] {
            return AudioDeviceDestroyIOProcID(s.device, s.proc) == noErr;
        });
        if (s.device != kAudioObjectUnknown) AudioHardwareDestroyAggregateDevice(s.device);
        if (s.tap != kAudioObjectUnknown) AudioHardwareDestroyProcessTap(s.tap);
        s.running = false; s.proc = nullptr;
        s.device = kAudioObjectUnknown; s.tap = kAudioObjectUnknown;
        s.description = nil; s.members.clear();
    }
#endif
    if (! fenced) return false; // valid is false; keep the callback's own fields alive
    s.generation = 0; s.productHost = 0; s.sink = nullptr; s.invalidate = nullptr; s.context = nullptr;
    return true;
}
}
