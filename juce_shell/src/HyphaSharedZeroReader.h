#pragma once
#include "HyphaLuSharedZero.h"
#include "HyphaThreadName.h"
#include "HyphaMetricSharedZero.h"
#include <mutex>
#include <functional>
#include <optional>
#include <utility>

namespace hypha::shared_zero
{
// Processor-lifetime I/O reader. The publisher and its locks stay separate.
// UI reads immutable copies only; blocked filesystem calls never hold mutex.
class Reader final : private juce::Thread
{
    using Face = metric_needle::Face;
    using Metric = metric_needle::SharedReferenceZero;
    struct MetricKey
    {
        juce::String scope; Face face; std::uint32_t rate{}, channels{}; bool readable{};
        bool operator==(const MetricKey& o) const noexcept
        { return scope==o.scope && face==o.face && rate==o.rate && channels==o.channels && readable==o.readable; }
    };
    template<class K,class V> struct Work
    {
        std::optional<K> key;
        std::optional<V> value;
        juce::int64 written{}, offered{};
        std::uint64_t generation{};
        bool pending{};
    };
public:
    Reader(): juce::Thread("Hypha shared reference read") {}
    Reader(const juce::File& luRoot,const juce::File& metricRoot,std::function<void()> before={})
        : juce::Thread("Hypha shared reference read"), luReader(luRoot), metricReader(metricRoot), beforeRead(std::move(before)) {}
    ~Reader() override { signalThreadShouldExit(); notify(); stopThread(-1); }
    lu_needle::Facts lu(const juce::String& scope)
    {
        return offer(luWork,scope,lu_needle::Facts{});
    }
    Metric metric(const juce::String& scope,Face face,std::uint32_t rate,std::uint32_t channels,bool readable)
    {
        Metric absent; absent.face=face;
        return offer(metricWork,MetricKey{scope,face,rate,channels,readable},absent);
    }
private:
    template<class K,class V> V offer(Work<K,V>& work,const K& key,V absent)
    {
        const auto now=juce::Time::currentTimeMillis();
        std::unique_lock<std::mutex> guard(mutex,std::try_to_lock);
        if(!guard.owns_lock()) return absent;
        if(!work.key || !(*work.key==key))
        {
            work.key=key; ++work.generation;work.value.reset();work.written=0;work.offered=0;
            work.pending=true;
        }
        // Backward clocks expire both last offer and lease; ask again.
        if(work.offered==0 || now<work.offered || now-work.offered>=250)
        {work.offered=now;work.pending=true;}
        if(work.pending)
        {
            if(!isThreadRunning() && !startThread(juce::Thread::Priority::low)) return absent;
            notify();
        }
        return work.value && work.written>0 && now>=work.written && now-work.written<1500
            ? *work.value : absent;
    }
    using LuWork=Work<juce::String,lu_needle::Facts>;
    using MetricWork=Work<MetricKey,Metric>;
    template<class K,class V,class F> void read(Work<K,V>& work,F&& callback)
    {
        std::optional<K> key;std::uint64_t generation{};
        {
            std::lock_guard<std::mutex> guard(mutex);
            if(!work.pending)return;work.pending=false;key=work.key;generation=work.generation;
        }
        if(!key)return;
        // No lock around any I/O or decoding.
        if(beforeRead) beforeRead(); // injectable fixture delay, production leaves empty
        auto pair=callback(*key);
        std::lock_guard<std::mutex> guard(mutex);
        if(work.generation!=generation || !work.key || !(*work.key==*key))return;
        work.value=std::move(pair.first);work.written=pair.second;
    }
    void run() override
    { ::hypha::nameThisThread ("hypha-zero-read");
        while(!threadShouldExit())
        {
            read(luWork,[&](const juce::String& key){
                auto value=luReader.read(key,juce::Time::currentTimeMillis());
                return std::make_pair(std::move(value),luReader.publisherTime());
            });
            if(threadShouldExit())return;
            read(metricWork,[&](const MetricKey& key){
                auto value=metricReader.read(key.scope,key.face,key.rate,key.channels,key.readable,
                                             juce::Time::currentTimeMillis());
                return std::make_pair(std::move(value),metricReader.publisherTime(key.face));
            });
            // offer が次の読みを置くたびに起こす。用が無い間は眠る。
            wait(-1);
        }
    }
    std::mutex mutex;
    LuWork luWork;
    MetricWork metricWork;
    lu_needle::SharedZero luReader;
    metric_needle::SharedMetricZero metricReader;
    std::function<void()> beforeRead;
};
}
