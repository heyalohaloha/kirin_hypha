#import <AppKit/AppKit.h>
#include "HyphaMeasureOpenPlatform.h"

namespace hypha::measure_open
{
void launchSavedFile (const char* path, std::function<void (bool)> completion)
{
    if (! hasSavedPath (path)) { completion (false); return; }
    @autoreleasepool
    {
        auto* workspace = NSWorkspace.sharedWorkspace;
        auto* application = [workspace URLForApplicationWithBundleIdentifier:@"com.kirinmastering.lens"];
        auto* filename = [NSString stringWithUTF8String:path];
        if (!application || !filename) { completion (false); return; }
        auto* document = [NSURL fileURLWithPath:filename isDirectory:NO];
        auto* config = NSWorkspaceOpenConfiguration.configuration;
        [workspace openURLs:@[document] withApplicationAtURL:application configuration:config
            completionHandler:^(NSRunningApplication* launched, NSError* error) {
                completion (launched != nil && error == nil);
            }];
    }
}
}
