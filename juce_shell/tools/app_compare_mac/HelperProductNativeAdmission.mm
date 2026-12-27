#include <algorithm>
#import <AppKit/AppKit.h>
#include "HelperLive.h"
#include "HelperLaunchContract.h"
#include "HelperProductCloseReceiver.h"
#include "HelperProductAudioSender.h"
#include "ProductPickerSheet.h"
#include "HelperProductAppReceiver.h"
#include "HelperProductTapAudioOwner.h"
#include "TapWireAdapter.h"
#include "../../src/app_compare/PostHelperProductFacts.h"
#include <new>

namespace hypha::app_compare::mac
{
namespace
{
class InstalledNativeFacts final : public ProductNativeAdmissionSource
{
public:
    bool available() const noexcept override
    {
        if (@available(macOS 14.2, *))
        {
            auto* bundle = NSBundle.mainBundle;
            auto* usage = [bundle objectForInfoDictionaryKey:@"NSAudioCaptureUsageDescription"];
            return [bundle.bundleIdentifier isEqualToString:@"com.kirinmastering.hypha.apphelper"]
                && [usage isKindOfClass:NSString.class] && [(NSString*)usage length] > 0;
        }
        return false;
    }

    Admission currentPermission(std::uint64_t epoch) const noexcept override
    {
        if (! epoch || ! available())
            return {};
        const auto facts = currentNativeFormat();
        if (facts.rateHz == 0)
            return {};
        // Called under the authenticated picker/start protocol; this only
        // admits that attempt. It does not grant or preflight OS consent.
        return {epoch, {facts.rateHz, 2}, facts.formatGeneration, facts.clockDomain};
    }
};
}

std::unique_ptr<ProductNativeAdmissionSource> makeVerifiedProductNativeAdmission() noexcept
{
    return std::unique_ptr<ProductNativeAdmissionSource>(new (std::nothrow) InstalledNativeFacts());
}
}
