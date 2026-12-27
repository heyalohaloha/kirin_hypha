#include "../src/HyphaUiWriteQueue.h"
#include <cassert>
#include <iostream>
#include <vector>
#include <algorithm>
using namespace hypha::ui_write;
using namespace std::chrono_literals;
int main()
{
    Queue q;
    std::atomic<bool> entered{false}, released{false};
    const auto blocker = q.submit("fake-blocker","",true,{},[&](const Queue::Guard&){
        entered=true; while(!released) std::this_thread::yield();
        std::this_thread::sleep_for(200ms);return true;
    });
    while(!entered) std::this_thread::yield();
    std::vector<Queue::Receipt> receipts;
    std::atomic<int> final{-1}, count{0};
    auto life=Queue::lifetime();
    auto max=Queue::Clock::duration::zero();
    for(int i=0;i<100;++i)
    {
        const auto start=Queue::Clock::now();
        receipts.push_back(q.submit("fake-file","",false,life,[&,i](const Queue::Guard& ok){
            if(!ok())return false;
            final=i; ++count; return true;
        }));
        max=std::max(max,Queue::Clock::now()-start);
    }
    auto stale=q.submit("expired","",false,life,[&](const Queue::Guard&){assert(false);return false;},Queue::Clock::now()-1501ms);
    auto gone=Queue::lifetime();
    auto cancelled=q.submit("cancelled","",false,gone,[&](const Queue::Guard&){assert(false);return false;});
    Queue::cancel(gone);
    std::atomic<int> fields{0};
    auto lang=q.submit("ui-settings","language",true,{},[&](const Queue::Guard&){fields|=1;return true;});
    auto hover=q.submit("ui-settings","hover",true,{},[&](const Queue::Guard&){fields|=2;return true;});
    released=true;
    auto wait=[&](const Queue::Receipt& r){
        const auto deadline=Queue::Clock::now()+2s;
        while(!Queue::finished(r) && Queue::Clock::now()<deadline)std::this_thread::yield();
        assert(Queue::finished(r));
    };
    wait(hover); wait(stale); wait(cancelled);
    assert(count==1 && final==99 && fields==3);
    for(int i=0;i<99;++i) assert(receipts[i]->load()==Queue::Result::superseded);
    assert(receipts.back()->load()==Queue::Result::persisted);
    assert(stale->load()==Queue::Result::expired && cancelled->load()==Queue::Result::cancelled);
    assert(Queue::persisted(lang)&&Queue::persisted(hover));
    auto maxMs=std::chrono::duration<double,std::milli>(max).count();
    std::cout<<"100 submissions, max enqueue "<<maxMs<<" ms; 99 superseded, final 99; 200ms fake blocked; expired/cancelled omitted; independent keys retained\n";
    assert(maxMs<2.0);
    assert(q.stopFor(2s));
    // g: a final persistent preference is drained by the ordinary join.
    {
        Queue g;
        auto r=g.submit("saved-before-close","",true,{},[](const Queue::Guard&){
            std::this_thread::sleep_for(200ms);return true;
        });
        assert(g.stopFor(2s) && Queue::persisted(r));
    }
    // h: simulated 5-second write; only the shared state survives queue destruction.
    // Injectable pin proves the deadline and lifetime logic, not native loader pinning.
    auto enteredSlow=std::make_shared<std::atomic<bool>>(false);
    auto finishedSlow=std::make_shared<std::atomic<bool>>(false);
    auto pinCalled=std::make_shared<std::atomic<bool>>(false);
    Queue::Receipt late;
    double stopMs=0;
    {
        Queue h([pinCalled]{*pinCalled=true;return true;});
        late=h.submit("slow","",true,{},[enteredSlow,finishedSlow](const Queue::Guard&){
            *enteredSlow=true; std::this_thread::sleep_for(5s); *finishedSlow=true;return true;
        });
        while(!*enteredSlow) std::this_thread::yield();
        const auto start=Queue::Clock::now();
        assert(!h.stopFor(2s) && h.exceededDeadline() && *pinCalled);
        stopMs=std::chrono::duration<double,std::milli>(Queue::Clock::now()-start).count();
        assert(stopMs>=1990 && stopMs<2250 && !*finishedSlow);
    }
    const auto deadline=Queue::Clock::now()+5s;
    while(!Queue::finished(late) && Queue::Clock::now()<deadline)std::this_thread::yield();
    assert(*finishedSlow && Queue::persisted(late));
    std::cout<<"g:200ms final durable joined; h:5s fake write, close "<<stopMs<<" ms, independent state completed after owner deletion (simulated pin)\n";
}
