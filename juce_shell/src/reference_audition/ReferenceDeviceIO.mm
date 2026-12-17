#include "ReferenceDeviceIO.h"
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <fcntl.h>

namespace hypha::reference_audition::revision_detail
{
namespace
{
juce::File helperFile()
{
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (auto* fixture = DeviceIO::helperForTest.load()) return *fixture;
#endif
#ifdef KIRIN_REFERENCE_DEVICE_HELPER
    return juce::File (KIRIN_REFERENCE_DEVICE_HELPER);
#else
    Dl_info image {};
    if (!dladdr (reinterpret_cast<const void*> (&helperFile), &image) || !image.dli_fname) return {};
    return juce::File (image.dli_fname).getParentDirectory().getSiblingFile ("Helpers")
        .getChildFile ("KirinReferenceDeviceReader");
#endif
}
}

DeviceIO::DeviceIO (const juce::String& path, Clock::time_point until, const std::atomic<bool>& stop,
                    const std::atomic<std::uint64_t>* retired, std::uint64_t open)
    : source (path), deadline (until), shutdownRequested (stop), retiredGeneration (retired), generation (open)
{
    if (cancelled() || Clock::now() >= deadline) return;
    @autoreleasepool
    {
        int pair[2];
        if (::socketpair (AF_UNIX, SOCK_STREAM, 0, pair) != 0) return;
        socket = pair[0];
        NSFileHandle* peer = [[NSFileHandle alloc] initWithFileDescriptor:pair[1] closeOnDealloc:YES];
        const int one = 1;
        const timeval timeout {0, 50000};
        if (::fcntl (socket, F_SETFD, FD_CLOEXEC) == 0 && ::fcntl (pair[1], F_SETFD, FD_CLOEXEC) == 0
            && ::setsockopt (socket, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) == 0
            && ::setsockopt (socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0
            && ::setsockopt (socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == 0
            && !cancelled() && Clock::now() < deadline)
        {
            NSTask* task = [[NSTask alloc] init];
            task.environment = @{};
            task.executableURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:helperFile().getFullPathName().toRawUTF8()]];
            task.arguments = @[[NSString stringWithUTF8String:path.toRawUTF8()]];
            task.standardInput = peer;
            if ([task launchAndReturnError:nullptr]) process = (__bridge_retained void*) task;
        }
        [peer closeFile];
        if (process == nullptr)
        {
            ::close (socket);
            socket = -1;
        }
    }
}

DeviceIO::~DeviceIO()
{
    if (socket >= 0) ::close (socket);
    @autoreleasepool
    {
        NSTask* task = (__bridge_transfer NSTask*) process;
        if (task.running) [task terminate];
        // Foundation owns child reaping. No completion handler calls into the plug-in.
    }
}
}
