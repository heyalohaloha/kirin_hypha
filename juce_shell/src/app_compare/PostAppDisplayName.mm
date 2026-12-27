#include "PostHelperRefControl.h"
#import <AppKit/AppKit.h>

namespace hypha::app_compare
{
// Read once on the control worker, between two checks of the chosen birth
// identity. The label never goes into a command, a project or a log.
PostAppSnapshot::DisplayName postAppDisplayName(int pid) noexcept
{
    PostAppSnapshot::DisplayName result {};
    @autoreleasepool {
        auto* app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if (app.processIdentifier != pid || app.terminated) return {};
        auto* name = [[app.localizedName componentsSeparatedByCharactersInSet:
            NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
        NSUInteger used = 0;
        [name getBytes:result.data() maxLength:result.size() - 1 usedLength:&used
              encoding:NSUTF8StringEncoding options:0 range:NSMakeRange(0, name.length)
              remainingRange:nullptr];
        result[used] = 0;
    }
    return result;
}

// Called only by the editor for an already selected process, never by audio IO.
bool postAppIconPixels (std::int64_t pid, int size, std::uint8_t* rgba)
{
    if (pid <= 1 || pid > INT32_MAX || size < 1 || size > 64 || ! rgba || ! [NSThread isMainThread])
        return false;
    @autoreleasepool {
        auto* app = [NSRunningApplication runningApplicationWithProcessIdentifier:static_cast<pid_t> (pid)];
        if (app.processIdentifier != pid || app.terminated) return false;
        auto* image = [app.icon CGImageForProposedRect:nullptr context:nil hints:nil];
        if (! image) return false;
        auto* space = CGColorSpaceCreateDeviceRGB();
        if (! space) return false;
        auto* context = CGBitmapContextCreate (rgba, size, size, 8, 4 * size, space,
            static_cast<CGBitmapInfo> (kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease (space);
        if (! context) return false;
        CGContextSetInterpolationQuality (context, kCGInterpolationHigh);
        CGContextDrawImage (context, CGRectMake (0, 0, size, size), image);
        CGContextRelease (context);
        return ! app.terminated;
    }
}
}
