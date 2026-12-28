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
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

#if defined(HYPHA_APP_LEGACY_QA_TARGET) && defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
#error The standalone QA helper must not be linked with product admission.
#endif

namespace {
namespace mac = hypha::app_compare::mac;
namespace wire = kirin::app_compare::wire;

// Headless launch proof. An anonymous stream socketpair has no externally
// reachable endpoint. This deliberately does not touch Core Audio or TCC.
int syntheticSmoke()
{
    using Packet = std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes>;
    int fd[2]{};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fd) != 0) return 1;
    struct ClosePair { int* fd; ~ClosePair() { close(fd[0]); close(fd[1]); } } cleanup{fd};
    uid_t uid{}; gid_t gid{};
    if (getpeereid(fd[0], &uid, &gid) != 0 || uid != geteuid()
        || !mac::HelperLive::validEndpoint(fd[0],getpid())
        || mac::HelperLive::validEndpoint(fd[0],1)) return 2;
    mac::TapWireAdapter producer{};
    producer.identity = {1,2,1,1};
    producer.clockDomain = producer.tickNumerator = producer.tickDenominator = 1;
    Packet scratch{}, received{};
    constexpr float stereo[]{0.125f, -0.125f};
    auto n = producer.encode({{48000,2}, stereo,1,1,1}, scratch.data(), scratch.size());
    wire::Audio packet{};
    auto sendTest = [&](std::size_t count) {
        std::array<std::uint8_t,4> len{}, from{};
        wire::store32(len.data(),static_cast<std::uint32_t>(count));
        if(send(fd[0],len.data(),len.size(),MSG_DONTWAIT)!=static_cast<ssize_t>(len.size())
            || send(fd[0],scratch.data(),count,MSG_DONTWAIT)!=static_cast<ssize_t>(count)
            || recv(fd[1],from.data(),from.size(),MSG_WAITALL)!=static_cast<ssize_t>(from.size())
            || wire::load32(from.data())!=count) return false;
        return recv(fd[1],received.data(),count,MSG_WAITALL)==static_cast<ssize_t>(count);
    };
    if (!n || !sendTest(n) || wire::decodeAudio(received.data(), n, packet) != wire::Error::none
           || packet.frames != 1 || packet.identity.generation != 1) return 3;
    producer.stop(scratch.data(), scratch.size());
    for (auto b : scratch) if (b != 0) return 4;
    n = wire::headerBytes + wire::controlBytes;
    if (!wire::writeEnvelope(scratch.data(), n, wire::Kind::control, producer.identity, wire::controlBytes)) return 5;
    scratch[wire::headerBytes] = static_cast<std::uint8_t>(wire::ControlEvent::invalidate);
    scratch[wire::headerBytes + 1] = static_cast<std::uint8_t>(wire::State::stopped);
    wire::Control control{};
    if (!sendTest(n) || wire::decodeControl(received.data(), n, control) != wire::Error::none
            || control.event != wire::ControlEvent::invalidate || control.state != wire::State::stopped) return 6;
    producer.stop(scratch.data(), scratch.size());
    if (producer.encode({{48000,2}, stereo,1,2,1},scratch.data(),scratch.size()) != 0) return 7;
    volatile std::uint8_t* bytes = received.data();
    for (std::size_t i=0;i<received.size();++i) bytes[i]=0;

    {
        // The picker's words follow the screen language POST hands over, from this bundle's catalog.
        using Screen = hypha::app_compare::PostHelperScreenLanguage;
        if (! [mac::pickerText(@"Cancel", Screen::english) isEqualToString:@"Cancel"]
            || ! [mac::pickerText(@"Cancel", Screen::japanese) isEqualToString:@"\u30ad\u30e3\u30f3\u30bb\u30eb"]
            || hypha::app_compare::postHelperScreenLanguage("en") != Screen::english
            || hypha::app_compare::postHelperScreenLanguage(nullptr) != Screen::system) return 21;
    }
    // Synthetic product bootstrap framing only; no permission/UI/process launch.
    namespace product = hypha::app_compare;
    {
        // The alive mark is four zero bytes, and the receiver reads it as no frame.
        mac::ProductAliveMark alive;
        std::array<std::uint8_t,4> mark{{1,1,1,1}};
        const auto now = std::chrono::steady_clock::now();
        if (! alive.service(fd[0], true, now) || alive.partial()
            || recv(fd[1], mark.data(), mark.size(), MSG_WAITALL) != 4
            || mark != std::array<std::uint8_t,4>{}) return 19;
        if (! alive.service(fd[0], true, now) || recv(fd[1], mark.data(), mark.size(), MSG_DONTWAIT) >= 0) return 20;
    }
    const char* productArguments[] {"HyphaAppHelper", "--product-private-fd", "3"};
    const char* wrongDescriptor[] {"HyphaAppHelper", "--product-private-fd", "4"};
    if (! mac::matchProductBootstrapArguments(3, productArguments)
        || mac::matchProductBootstrapArguments(3, wrongDescriptor)
        || mac::parseQaLaunch(3, productArguments)) return 8;
    const product::PostHelperHello offer {product::PostHelperHelloKind::offer, 7, 11, 19};
    auto reply = offer;
    reply.kind = product::PostHelperHelloKind::reply;
    std::array<std::uint8_t, product::postHelperHelloBytes> helloBytes {};
    product::PostHelperHello decoded {};
    if (! product::writePostHelperHello(helloBytes.data(), helloBytes.size(), reply)
        || product::readPostHelperHello(helloBytes.data(), helloBytes.size() - 1, decoded)
        || ! product::readPostHelperHello(helloBytes.data(), helloBytes.size(), decoded)
        || product::admitPostHelperHello(offer, decoded, false)
        || ! product::admitPostHelperHello(offer, decoded, true)) return 9;
    --decoded.epoch;
    if (product::admitPostHelperHello(offer, decoded, true)) return 10;
    if (! product::writePostHelperPrivateClose(helloBytes.data(), helloBytes.size(), offer)
        || ! product::acceptPostHelperPrivateClose(helloBytes.data(), helloBytes.size(), offer)
        || product::acceptPostHelperPrivateClose(helloBytes.data(), helloBytes.size() - 1, offer)
        || product::readPostHelperHello(helloBytes.data(), helloBytes.size(), decoded)) return 11;
    auto different = offer;
    ++different.epoch;
    if (product::acceptPostHelperPrivateClose(helloBytes.data(), helloBytes.size(), different)) return 12;
    different = offer;
    ++different.challengeHigh;
    if (product::acceptPostHelperPrivateClose(helloBytes.data(), helloBytes.size(), different)) return 12;

    // Entirely in-memory synthetic frame; no capture or socket writer.
    mac::ProductAudioFrameEncoder encoder(offer, {48000, 2}, 7, 2, 1, 1, 1);
    const auto framed = encoder.frame(offer.epoch, true, {{48000,2}, stereo,1,10,7});
    const auto prefix = mac::ProductAudioFrameEncoder::prefixBytes;
    if (framed <= prefix || wire::load32(encoder.data()) != framed - prefix
        || wire::decodeAudio(encoder.data() + prefix, framed - prefix, packet) != wire::Error::none
        || packet.identity.sessionLow != offer.challengeLow || packet.identity.sessionHigh != offer.challengeHigh
        || packet.identity.generation != 7 || packet.identity.formatGeneration != 2
        || encoder.frame(offer.epoch, true, {{48000,2}, stereo,1,11,7}) != 0)
        return 13;
    mac::ProductAudioFrameEncoder notPermitted(offer, {48000, 2}, 7, 2, 1, 1, 1);
    if (notPermitted.frame(offer.epoch, false, {{48000,2}, stereo,1,10,7}) != 0)
        return 14;

    // If consent is revoked while queued, the old frame must be erased and
    // even a subsequent affirmative value cannot re-arm that encoder.
    if (encoder.frame(offer.epoch, false, {{48000,2}, stereo,1,11,7}) != 0
        || encoder.size() != 0
        || ! std::all_of(encoder.data(), encoder.data() + framed,
                        [](std::uint8_t byte) { return byte == 0; })
        || encoder.frame(offer.epoch, true, {{48000,2}, stereo,1,12,7}) != 0)
        return 15;

    // Fake identities only. An ordinary app can belong to launchd. Neither a
    // row with a re-used PID nor a second click can confirm selection.
    static_assert([]() constexpr {
        mac::ProductPickerSelection selected;
        constexpr mac::ProcessIdentity displayed {10, 100, 2, 1};
        constexpr mac::ProcessIdentity recycled {10, 100, 3, 1};
        selected.open(1);
        if (selected.select(1, displayed, recycled, 15, 16, true, true).pid
            || selected.select(1, displayed, displayed, 15, 16, true, true).pid)
            return false;
        selected.open(2);
        return ! mac::sameOwnedProcess(displayed, displayed)
            && ! selected.select(2, displayed, displayed, 15, 16, false, true).pid
            && selected.select(2, displayed, displayed, 15, 16, true, true).pid == 10;
    }());
    // Product selection/start are separate from audio and from the QA ABI.
    std::array<std::uint8_t, product::postHelperSelectionBytes> selectionBytes{}, startBytes{};
    constexpr product::PostHelperSelection choice {product::PostHelperSelectionKind::selected, 42, 12, 432, {'T','e','s','t'}};
    constexpr product::PostHelperSelection start {product::PostHelperSelectionKind::start};
    product::PostHelperSelection decodedChoice {};
    product::PostHelperSelectionExchange exchange(offer);
    if (! product::writePostHelperSelection(selectionBytes.data(), selectionBytes.size(), offer, choice)
        || ! product::writePostHelperSelection(startBytes.data(), startBytes.size(), offer, start)
        || exchange.start(startBytes.data(), startBytes.size())
        || exchange.select(selectionBytes.data(), selectionBytes.size() - 1, decodedChoice)
        || ! exchange.select(selectionBytes.data(), selectionBytes.size(), decodedChoice)
        || decodedChoice.pid != choice.pid || decodedChoice.birthSeconds != choice.birthSeconds
        || decodedChoice.displayName != choice.displayName
        || exchange.select(selectionBytes.data(), selectionBytes.size(), decodedChoice)
        || ! exchange.start(startBytes.data(), startBytes.size())
        || exchange.start(startBytes.data(), startBytes.size()))
        return 16;
    auto retiredOffer = offer;
    ++retiredOffer.epoch;
    if (product::readPostHelperSelection(startBytes.data(), startBytes.size(), retiredOffer,
                                         product::PostHelperSelectionKind::start, decodedChoice)
        || product::readPostHelperSelection(selectionBytes.data(), selectionBytes.size(), offer,
                                            product::PostHelperSelectionKind::start, decodedChoice))
        return 17;
    startBytes[32] = 42; // a start cannot choose the process
    if (product::readPostHelperSelection(startBytes.data(), startBytes.size(), offer,
                                         product::PostHelperSelectionKind::start, decodedChoice))
        return 18;
    return 0;
}
}
#if defined(HYPHA_APP_LEGACY_QA_TARGET)
@interface AppHelperDelegate : NSObject <NSApplicationDelegate> {
@public
    mac::HelperLive* live;
    mac::ProcessIdentity authorized;
    pid_t launcher;
    NSWindow* window;
    NSPopUpButton* choices;
    NSTextField* status;
    NSArray<NSRunningApplication*>* apps;
}
@end
@implementation AppHelperDelegate
- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,480,150)
          styleMask:(NSWindowStyleMaskTitled|NSWindowStyleMaskClosable)
          backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Hypha APP QA";
    window.releasedWhenClosed=NO;
    choices=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(20,89,440,28) pullsDown:NO];
    [choices addItemWithTitle:[NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"比較する試験用アプリを選ぶ")]];
    NSMutableArray<NSRunningApplication*>* candidates=[NSMutableArray array];
    for(NSRunningApplication* app in NSWorkspace.sharedWorkspace.runningApplications) {
        if(app.processIdentifier!=authorized.pid) continue;
        [candidates addObject:app];
        [choices addItemWithTitle:[NSString stringWithFormat:@"%@ (%d)",app.localizedName ?: [NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"名称なし")],app.processIdentifier]];
    }
    apps=[candidates copy];
    choices.target=self; choices.action=@selector(selectApp:);
    status=[NSTextField labelWithString:[NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"アプリはまだ選ばれていません。")]];
    status.frame=NSMakeRect(20,20,440,24);
    NSButton* stop=[NSButton buttonWithTitle:[NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"止める")] target:self action:@selector(stopApp:)];
    stop.frame=NSMakeRect(20,46,105,26);
    [window.contentView addSubview:choices]; [window.contentView addSubview:stop]; [window.contentView addSubview:status];
    [window center]; [window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [NSTimer scheduledTimerWithTimeInterval:0.005 target:self selector:@selector(pump:) userInfo:nil repeats:YES];
}
- (void)selectApp:(id)sender {
    (void)sender;
    NSInteger i=choices.indexOfSelectedItem-1;
    if(i<0 || static_cast<NSUInteger>(i)>=apps.count) { [self stopApp:nil]; return; }
    NSRunningApplication* selected=apps[static_cast<NSUInteger>(i)];
    const auto now=mac::identifyProcess(selected.processIdentifier,launcher);
    bool started=!selected.terminated && mac::sameOwnedProcess(authorized,now)
        && live->start(authorized);
    status.stringValue=started ? [NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"受け手を確認しています。")] : [NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"比較を開始できません。")];
    if(!started) [choices selectItemAtIndex:0];
}
- (void)stopApp:(id)sender {
    (void)sender;
    live->stop();
    [choices selectItemAtIndex:0];
    status.stringValue=[NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"停止しました。")];
}
- (void)pump:(NSTimer*)timer {
    (void)timer;
    if (choices.indexOfSelectedItem > 0 && !live->service()) {
        [choices selectItemAtIndex:0];
        status.stringValue=[NSString stringWithUTF8String:reinterpret_cast<const char*>(u8"比較を停止しました。")];
    }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
    (void)app; return YES;
}
- (void)applicationWillTerminate:(NSNotification*)note { (void)note; live->stop(); }
@end
#endif

int main(int argc, const char* argv[])
{
    @autoreleasepool {
        if (argc == 2 && std::strcmp(argv[1], "--synthetic-smoke") == 0)
            return syntheticSmoke();
        if (mac::matchProductBootstrapArguments(argc, argv))
        {
#if defined(HYPHA_APP_NATIVE_ADMISSION_TARGET)
            auto nativeAdmission = mac::makeVerifiedProductNativeAdmission();
            if (nativeAdmission && nativeAdmission->available())
            {
                mac::HelperProductTapAudioOwner audio(*nativeAdmission);
                mac::HelperProductAppReceiver receiver(audio);
                return mac::runProductHelperEntry(argc, argv, &receiver);
            }
#endif
            // No active production admission provider: fail closed before
            // answering the hello, and never fall into the QA start path.
            return mac::runProductHelperEntry(argc, argv, nullptr);
        }
#if defined(HYPHA_APP_LEGACY_QA_TARGET)
        const auto options=mac::parseQaLaunch(argc,argv);
        if (!options || options.sourcePid==getpid()) return 78;
        const auto fd=options.receiverFd, pid=options.sourcePid;
        const auto launcher=getppid();
        const auto source=mac::identifyProcess(pid,launcher);
        if (launcher<=1 || !source.pid || !mac::HelperLive::validEndpoint(fd,launcher)
            || fcntl(fd,F_SETFD,FD_CLOEXEC)==-1) return 78;
        mac::HelperLive session(fd,launcher);
        auto* app=[NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) AppHelperDelegate* delegate=[AppHelperDelegate new];
        delegate->live=&session;
        delegate->authorized=source;
        delegate->launcher=launcher;
        app.delegate=delegate;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app run];
        return 0;
#else
        return 78; // No alternate capture path in a product or inert helper.
#endif
    }
}
