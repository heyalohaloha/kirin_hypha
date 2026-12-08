#import <AppKit/AppKit.h>
#include "HelperLive.h"
#include "TapWireAdapter.h"
#include <array>
#include <cerrno>
#include <cstring>
#include <climits>
#include <fcntl.h>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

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
    return 0;
}
}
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
    [choices addItemWithTitle:@"比較する試験用アプリを選ぶ"];
    NSMutableArray<NSRunningApplication*>* candidates=[NSMutableArray array];
    for(NSRunningApplication* app in NSWorkspace.sharedWorkspace.runningApplications) {
        if(app.processIdentifier!=authorized.pid) continue;
        [candidates addObject:app];
        [choices addItemWithTitle:[NSString stringWithFormat:@"%@ (%d)",app.localizedName ?: @"名称なし",app.processIdentifier]];
    }
    apps=[candidates copy];
    choices.target=self; choices.action=@selector(selectApp:);
    status=[NSTextField labelWithString:@"アプリはまだ選ばれていません。"];
    status.frame=NSMakeRect(20,20,440,24);
    NSButton* stop=[NSButton buttonWithTitle:@"止める" target:self action:@selector(stopApp:)];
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
    bool started=!selected.terminated && now.pid==authorized.pid
        && now.birthSeconds==authorized.birthSeconds && now.birthMicroseconds==authorized.birthMicroseconds
        && live->start(authorized);
    status.stringValue=started ? @"受け手を確認しています。" : @"比較を開始できません。";
    if(!started) [choices selectItemAtIndex:0];
}
- (void)stopApp:(id)sender {
    (void)sender;
    live->stop();
    [choices selectItemAtIndex:0];
    status.stringValue=@"停止しました。";
}
- (void)pump:(NSTimer*)timer {
    (void)timer;
    if (choices.indexOfSelectedItem > 0 && !live->service()) {
        [choices selectItemAtIndex:0];
        status.stringValue=@"比較を停止しました。";
    }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
    (void)app; return YES;
}
- (void)applicationWillTerminate:(NSNotification*)note { (void)note; live->stop(); }
@end

int main(int argc, const char* argv[])
{
    @autoreleasepool {
        if (argc == 2 && std::strcmp(argv[1], "--synthetic-smoke") == 0)
            return syntheticSmoke();
        const bool isolate = argc==6 && std::strcmp(argv[5],"--isolate-qa-source")==0;
        if ((argc != 5 && !isolate) || std::strcmp(argv[1], "--receiver-fd") != 0
                                   || std::strcmp(argv[3], "--source-pid") != 0) return 78;
        const auto readNumber=[](const char* text) {
            char* end{};
            errno=0;
            const auto value=std::strtol(text,&end,10);
            return errno || !end || end==text || *end || value<1 || value>INT_MAX
                ? -1 : static_cast<int>(value);
        };
        const auto fd=readNumber(argv[2]);
        const auto pid=readNumber(argv[4]);
        if (pid<1 || pid==getpid()) return 78;
        const auto launcher=getppid();
        const auto source=mac::identifyProcess(pid,launcher);
        if (launcher<=1 || !source.pid || !mac::HelperLive::validEndpoint(fd,launcher)
            || fcntl(fd,F_SETFD,FD_CLOEXEC)==-1) return 78;
        mac::HelperLive session(fd,launcher,isolate);
        auto* app=[NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) AppHelperDelegate* delegate=[AppHelperDelegate new];
        delegate->live=&session;
        delegate->authorized=source;
        delegate->launcher=launcher;
        app.delegate=delegate;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app run];
        return 0;
    }
}
