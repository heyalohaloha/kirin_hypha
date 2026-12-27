#pragma once
#include <juce_core/juce_core.h>
#include "HyphaThreadName.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <vector>
#include <functional>

namespace hypha::metric_needle::demand_read
{
struct Key {
    juce::String scope; std::uint32_t rate{}, channels{};
    bool operator==(const Key& o) const noexcept {return scope==o.scope && rate==o.rate && channels==o.channels;}
};
struct Lease {
    juce::File file; juce::int64 written{};
    bool live(juce::int64 now) const noexcept {return written>0 && now>=written && now-written<1500;}
};
inline bool valid(const Key& k) {
    return k.scope.length()==64 && k.scope.containsOnly("0123456789abcdef")
        && k.rate>=8000 && k.rate<=384000 && k.rate%10==0 && (k.channels==1 || k.channels==2);
}
// Exactly the previous text/format/time decoding rules. The filename is the peer token.
inline std::optional<Lease> read(const juce::File& root,const Key& k,const juce::File& file) {
    const auto directory=root.getChildFile(k.scope);
    if(file==juce::File{} || file.getParentDirectory()!=directory || root.isSymbolicLink()
        || directory.isSymbolicLink() || file.isSymbolicLink() || file.getSize()<=0 || file.getSize()>128) return {};
    const auto lines=juce::StringArray::fromLines(file.loadFileAsString());
    if(lines.size()<3 || lines.size()>4 || lines[0]!="KHMD1" || lines[1]!=k.scope
        || (lines.size()==4 && lines[3].isNotEmpty())) return {};
    const auto fields=juce::StringArray::fromTokens(lines[2]," ",{});
    if(fields.size()!=3 || fields[0]!=juce::String(k.rate) || fields[1]!=juce::String(k.channels)
        || fields[2].isEmpty() || fields[2].length()>18 || !fields[2].containsOnly("0123456789")) return {};
    return Lease{file,fields[2].getLargeIntValue()};
}
inline std::optional<Lease> choose(const std::vector<Lease>& list,juce::int64 now) {
    for(const auto& lease:list) if(lease.live(now)) return lease;
    return {};
}
class Reader final : private juce::Thread {
public:
    explicit Reader(juce::File directory,std::function<void()> hook={})
        : juce::Thread("Hypha metric demand read"),root(std::move(directory)),beforeRead(std::move(hook)){}
    ~Reader() override {signalThreadShouldExit();notify();stopThread(-1);}
    void invalidate() noexcept {++epoch;}
    bool wanted(const Key& k,juce::int64 now=juce::Time::currentTimeMillis()) {
        std::unique_lock<std::mutex> lock(mutex,std::try_to_lock);
        if(!lock.owns_lock())return false;
        const auto e=epoch.load();
        if(!valid(k)){reset({},e);return false;}
        if(!key || !(*key==k) || e!=currentEpoch){reset(k,e);}
        if(snapshot) {
            if(auto selected=choose(*snapshot,now); selected && now>=snapshotAt && now-snapshotAt<250) {
                pending=Job{k,e,generation,*selected};
            }
            snapshot.reset();
        }
        // A backward clock invalidates both the current receipt and next-offer time.
        if(offered && now<offered){reset(k,e);}
        if(!pending && !busy && (!offered || now-offered>=250)) {
            pending=Job{k,e,generation,{}};offered=now;
        }
        if(pending) {
            if(!isThreadRunning() && !startThread(juce::Thread::Priority::low))return false;
            notify();
        }
        return accepted && accepted->live(now) && acceptedAt>0 && now>=acceptedAt && now-acceptedAt<250;
    }
private:
    struct Job {Key key;std::uint64_t epoch{},generation{};std::optional<Lease> check;};
    void reset(std::optional<Key> k,std::uint64_t e) {
        key=std::move(k);currentEpoch=e;++generation;pending.reset();snapshot.reset();
        accepted.reset();acceptedAt=offered=0;
    }
    bool current(const Job& job) const noexcept {
        return key && *key==job.key && epoch.load()==job.epoch && generation==job.generation;
    }
    std::vector<Lease> scan(const Key& k,juce::int64 now) {
        std::vector<Lease> result;result.reserve(64);
        const auto directory=root.getChildFile(k.scope);
        if(root.isSymbolicLink() || directory.isSymbolicLink())return result;
        // Rotate exactly the old 63 additional candidates; prior selected peer first.
        if(auto last=read(root,k,lastPeer);last && last->live(now)){result.push_back(*last);return result;}
        lastPeer=juce::File{};
        if(iteratorDirectory!=directory){peers.reset();iteratorDirectory=directory;}
        if(!peers || *peers==juce::RangedDirectoryIterator{})peers.emplace(directory,false,"*.req",juce::File::findFiles);
        for(std::size_t n=0;n<63 && *peers!=juce::RangedDirectoryIterator{};++n) {
            if(threadShouldExit())break;
            const auto file=(**peers).getFile();++(*peers);
            if(auto candidate=read(root,k,file))result.push_back(*candidate);
        }
        return result;
    }
    void run() override { ::hypha::nameThisThread ("hypha-demand");
        while(!threadShouldExit()) {
            std::optional<Job> job;
            {std::lock_guard<std::mutex> lock(mutex);if(pending){job=std::move(pending);pending.reset();busy=true;}}
            if(!job){wait(-1);continue;} // wanted() が仕事を置くたびに起こす
            if(beforeRead)beforeRead();
            const auto now=juce::Time::currentTimeMillis();
            std::optional<Lease> verified;
            std::vector<Lease> inputs;
            if(job->check) {
                // UI chose on copied input. Re-read just that peer, immediately before
                // publication; token/path, scope, format and publisher time must agree.
                auto r=read(root,job->key,job->check->file);
                if(r && r->written==job->check->written && r->live(juce::Time::currentTimeMillis())) {
                    verified=r;lastPeer=r->file;
                }
            } else inputs=scan(job->key,now);
            {std::lock_guard<std::mutex> lock(mutex);
                busy=false;
                if(current(*job)) {
                    if(job->check) {accepted=verified;acceptedAt=verified?juce::Time::currentTimeMillis():0;}
                    else {snapshot=std::move(inputs);snapshotAt=juce::Time::currentTimeMillis();}
                }
            }
        }
    }
    juce::File root,lastPeer,iteratorDirectory;
    std::optional<juce::RangedDirectoryIterator> peers;
    std::function<void()> beforeRead;
    std::atomic<std::uint64_t> epoch{1};
    std::mutex mutex;
    std::optional<Key> key;
    std::uint64_t generation{},currentEpoch{};
    std::optional<Job> pending;
    bool busy{};
    juce::int64 offered{},acceptedAt{},snapshotAt{};
    std::optional<std::vector<Lease>> snapshot;
    std::optional<Lease> accepted;
};
}
