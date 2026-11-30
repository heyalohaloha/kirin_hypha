#pragma once
#include "../../src/local_blind/CountedPublicationSlot.h"
#include <atomic>
#include <thread>
#include <type_traits>

template<class T, class = void> struct HasRawPublicationControl : std::false_type {};
template<class T> struct HasRawPublicationControl<T, std::void_t<decltype (std::declval<T&>().control())>>
    : std::true_type {};

template<typename Require>
void countedPublicationLifetime (Require require)
{
    struct Value
    {
        explicit Value (std::atomic<int>& count) : destroyed (count) {}
        ~Value() { destroyed.fetch_add (1); }
        std::atomic<int>& destroyed;
        int marker = 9413;
    };
    using Slot = hypha::local_blind::CountedPublicationSlot<Value>;
    static_assert (!HasRawPublicationControl<Slot>::value);
    std::atomic<int> destroyed { 0 };
    Slot publication;
    require (publication.publish (std::make_unique<Value> (destroyed)), "publish initial counted storage");
    auto borrow = publication.borrowControl();
    require (borrow && borrow->marker == 9413, "reader can see the first publication");
    bool retained = false, acceptsNewReader = true, acceptsRealtime = true;
    std::thread writer ([&]
    {
        publication.retire();
        retained = !publication.collect();
        acceptsNewReader = static_cast<bool> (publication.borrowControl());
        acceptsRealtime = publication.withRealtime ([] (Value&) {});
    });
    writer.join();
    require (retained && !acceptsNewReader && !acceptsRealtime && destroyed.load() == 0,
             "retire denies new reads and leaves the counted reader's storage alive");
    require (borrow->marker == 9413, "the first counted reader can finish after retire");
    auto moved = std::move (borrow);
    require (!borrow && moved && destroyed.load() == 0, "moving a borrow never releases early");
    moved.reset();
    require (publication.collect() && destroyed.load() == 1, "collect frees after the last reader");
    require (publication.publish (std::make_unique<Value> (destroyed)), "next publication can re-open");
    require (publication.withRealtime ([] (Value&) {}), "RT uses its existing counted path");
    publication.retire();
    require (publication.collect() && destroyed.load() == 2, "replacement is collected normally");
}
