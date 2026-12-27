#pragma once
#include "TapShutdown.h"
#include "TapWireAdapter.h"
#include "HelperAckProof.h"
#include <array>
#include <cerrno>
#include <sys/un.h>
#include <time.h>
#include <atomic>
#include <mach/mach_time.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

namespace hypha::app_compare::mac {
class HelperLive {
    using Packet = std::array<std::uint8_t, TapWireAdapter::maxPacketBytes>;
    struct Slot { Packet bytes{}; std::size_t size{}; };
    std::array<Slot, 4> queue{};
    std::atomic<unsigned> read{0}, write{0};
    std::atomic<bool> invalid{false};
    TapWireAdapter adapter{};
    SelectedProcessTap tap;
    HelperAckProof proof;
    int fd;
    bool active{};
    bool disconnected{};
    const pid_t launcher;
    std::uint32_t generation{};
    HelperAckFraming incoming;
    std::uint64_t lastAck{}, lastAudio{};

    static void wipe(Packet& p) noexcept {
        volatile std::uint8_t* b=p.data();
        for(std::size_t i=0;i<p.size();++i) b[i]=0;
    }
    bool packet(const void* b, std::size_t n) noexcept {
        if(disconnected || n>TapWireAdapter::maxPacketBytes) return false;
        std::array<std::uint8_t,4> length{};
        wire::store32(length.data(),static_cast<std::uint32_t>(n));
        iovec segments[]={{length.data(),length.size()},{const_cast<void*>(b),n}};
        msghdr msg{};
        msg.msg_iov=segments;
        msg.msg_iovlen=2;
        if(sendmsg(fd,&msg,MSG_DONTWAIT)==static_cast<ssize_t>(n+length.size())) return true;
        // Never let a partially written record become another session's header.
        disconnected=true;
        shutdown(fd,SHUT_RDWR);
        return false;
    }
    bool control(wire::ControlEvent event, wire::State state) noexcept {
        std::array<std::uint8_t,wire::headerBytes+wire::controlBytes> msg{};
        if(!wire::writeEnvelope(msg.data(),msg.size(),wire::Kind::control,adapter.identity,wire::controlBytes)) return false;
        msg[wire::headerBytes]=static_cast<std::uint8_t>(event);
        msg[wire::headerBytes+1]=static_cast<std::uint8_t>(state);
        return packet(msg.data(),msg.size());
    }
    static bool audio(void* context,const TapBlock& block) noexcept {
        auto& s=*static_cast<HelperLive*>(context);
        const auto w=s.write.load(std::memory_order_relaxed);
        if(s.invalid.load(std::memory_order_acquire)
           || w-s.read.load(std::memory_order_acquire)>=s.queue.size()) {
            s.invalid.store(true,std::memory_order_release);
            return false;
        }
        auto& slot=s.queue[w%s.queue.size()];
        slot.size=s.adapter.encode(block,slot.bytes.data(),slot.bytes.size());
        if(!slot.size) {
            s.invalid.store(true,std::memory_order_release);
            return false;
        }
        s.write.store(w+1,std::memory_order_release);
        return true;
    }
    static void invalidate(void* context,std::uint64_t) noexcept {
        static_cast<HelperLive*>(context)->invalid.store(true,std::memory_order_release);
    }
    static std::uint64_t now() noexcept {
        return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    }
public:
    static bool validEndpoint(int fd, pid_t expectedPeer) noexcept {
        int type{}; socklen_t size=sizeof(type);
        sockaddr_storage peer{}; socklen_t len=sizeof(peer);
        uid_t uid{}; gid_t gid{};
        pid_t peerPid{}; socklen_t peerPidLen=sizeof(peerPid);
        const auto unnamed=offsetof(sockaddr_un,sun_path);
        if(fd<3 || getsockopt(fd,SOL_SOCKET,SO_TYPE,&type,&size)!=0 || type!=SOCK_STREAM
          || getpeername(fd,reinterpret_cast<sockaddr*>(&peer),&len)!=0 || peer.ss_family!=AF_UNIX
          || len<unnamed || len>sizeof(sockaddr_un) || getpeereid(fd,&uid,&gid)!=0 || uid!=geteuid()
          || expectedPeer<=1 || getsockopt(fd,SOL_LOCAL,LOCAL_PEERPID,&peerPid,&peerPidLen)!=0
          || peerPidLen!=sizeof(peerPid) || peerPid!=expectedPeer)
            return false;
        // Darwin returns an all-zero padded generic sockaddr (16 bytes) for
        // anonymous pairs on some versions, not invariably just sun_len/family.
        const auto* bytes=reinterpret_cast<const unsigned char*>(&peer);
        for(std::size_t i=unnamed;i<len;++i) if(bytes[i]) return false;
        return true;
    }
    explicit HelperLive(int fdIn,pid_t launcherPid)
        :fd(fdIn),launcher(launcherPid) {
        int yes=1;
        disconnected=setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof(yes))!=0;
    }
    ~HelperLive() { stop(); close(fd); }
    bool start(ProcessIdentity process) {
        stop();
        mach_timebase_info_data_t tb{};
        if(disconnected || generation==UINT32_MAX || launcher<=1 || process.parentPid!=static_cast<std::uint32_t>(launcher)
           || !sameOwnedProcess(process,identifyProcess(process.pid,launcher)) || mach_timebase_info(&tb)!=KERN_SUCCESS || !tb.denom) return false;
        adapter={};
        arc4random_buf(&adapter.identity.sessionLow, 16);
        adapter.identity.generation=++generation;
        adapter.identity.formatGeneration=1;
        proof.reset(adapter.identity);
        adapter.clockDomain=1;
        adapter.tickNumerator=tb.numer; adapter.tickDenominator=tb.denom;
        // This grants precisely the launcher's private channel after user
        // selection. No tap begins before the receiver acknowledges start.
        if(!control(wire::ControlEvent::start,wire::State::needsPermission)) return false;
        selected=process;
        lastAck=lastAudio=now();
        active=true; waiting=true;
        return true;
    }
    bool service() {
        if(!active) return false;
        if(launcher<=1 || getppid()!=launcher) { stop(); return false; }
        const auto t=now();
        if(helperLeaseExpired(t,lastAck) || (!waiting && helperLeaseExpired(t,lastAudio))) {
            stop(); return false;
        }
        for(int i=0;i<8;++i) {
            const auto n=recv(fd,incoming.writeAt(),incoming.remaining(),MSG_DONTWAIT);
            if(n<0 && errno==EINTR) continue;
            if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK)) break;
            if(n<=0) { disconnected=true; shutdown(fd,SHUT_RDWR); stop(); return false; }
            const auto frame=incoming.received(static_cast<std::size_t>(n));
            if(frame==HelperAckFraming::Read::invalid) {
                disconnected=true; shutdown(fd,SHUT_RDWR); stop(); return false;
            }
            if(frame==HelperAckFraming::Read::partial) continue;
            wire::Control c{};
            const auto event=wire::decodeControl(incoming.frame(),HelperAckFraming::payloadBytes,c)==wire::Error::none
                ? proof.accept(c, !waiting) : HelperAckProof::Event::invalid;
            if(event==HelperAckProof::Event::invalid) {
                disconnected=true; shutdown(fd,SHUT_RDWR); stop(); return false;
            }
            // An output observation is not the start/heartbeat acknowledgement.
            // Stale identities and observations cannot start, restart or prolong capture.
            if(event!=HelperAckProof::Event::receipt) continue;
            const auto receivedAt=now();
            if(helperLeaseExpired(receivedAt,lastAck) || (!waiting && helperLeaseExpired(receivedAt,lastAudio))) {
                stop(); return false;
            }
            lastAck=receivedAt;
            if(waiting) {
                waiting=false;
                if(tap.start(selected,true,adapter.identity.generation,&audio,&invalidate,this)!=StartResult::started
                    || !control(wire::ControlEvent::state,wire::State::audioValid)) {
                    stop(); return false;
                }
                lastAudio=now();
            }
        }
        if(helperLeaseExpired(now(),lastAck)) { stop(); return false; }
        if(waiting) return true;
        if(invalid.load(std::memory_order_acquire) || !tap.service(true)) { stop(); return false; }
        for(unsigned r=read.load(std::memory_order_relaxed), remaining=queue.size();
            remaining && r!=write.load(std::memory_order_acquire); --remaining) {
            auto& slot=queue[r%queue.size()];
            if(!packet(slot.bytes.data(),slot.size)) { stop(); return false; }
            wipe(slot.bytes); slot.size=0;
            read.store(++r,std::memory_order_release);
            lastAudio=now();
        }
        if(helperLeaseExpired(now(),lastAudio)) { stop(); return false; }
        return true;
    }
    void stop() noexcept {
        // Stop forwarding first and put E's invalidation ahead of reopening its
        // direct route. A sent packet is not proof of A restored or direct restored.
        invalid.store(true,std::memory_order_release);
        proof.invalidate();
        if(active) control(wire::ControlEvent::invalidate,wire::State::stopped);
        requireTapFence(tap.stop()); // callbacks quiesce before queue wipe
        active=false; waiting=false;
        for(auto& slot:queue) { wipe(slot.bytes); slot.size=0; }
        read.store(0); write.store(0); invalid.store(false);
    }
private:
    bool waiting{};
    ProcessIdentity selected{};
};
}
