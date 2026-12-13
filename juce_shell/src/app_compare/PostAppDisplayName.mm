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
}
