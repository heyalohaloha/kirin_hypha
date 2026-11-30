#pragma once
#include <cstdint>
#include <iostream>

#if JUCE_MAC && defined(KIRIN_HYPHA_WATCH_REQUEST_V1)
namespace hypha::tests::watch_request_fixture
{
// Owned synthetic receipts only. Keep both the selected-window proof and range verification.
template <typename Processor, typename View, typename ReadSelected, typename Publish,
          typename Eventually, typename Require>
std::uint64_t takeAfterSelection (Processor& processor, const juce::String& id, const View& expected,
                                  ReadSelected elected, Publish publish, Eventually eventually, Require require)
{
    const auto selected = elected();
    const auto boundAtOrBefore = juce::Time::currentTimeMillis();
    require (selected != 0, "a positive ticket must start with a selected fixture window");
    eventually ([&] { return elected() == selected && juce::Time::currentTimeMillis() > boundAtOrBefore; },
        "positive request is newer than its fixture window's selection", false);
    publish();
    std::uint64_t ticket = 0;
    bool invalid = true;
    View wanted {};
    const auto failure = "park a real Rust ticket before changing eligibility, fixture " + id;
    eventually ([&] { return processor.takeWatchViewRequest (selected, true, ticket, wanted, invalid); },
        failure.toRawUTF8(), false);
    require (ticket != 0 && !invalid && wanted == expected, "receipt is the actual pending view request");
    return ticket;
}

template <typename Publish, typename Update, typename Eventually, typename Require>
void requireRefusal (const juce::String& id, const char* expected, bool recording, const juce::var& wire,
                     Publish publish, Update update, Eventually eventually, Require require)
{
    auto code = juce::String();
    publish();
    eventually ([&] {
        update();
        const auto acks = wire["link"]["ack"];
        if (const auto* rows = acks.getArray())
            for (const auto& row : *rows)
                if (row["request_id"].toString() == id) code = row["code"].toString();
        return code.isNotEmpty();
    }, "a fresh exact-target request must get the truthful refusal", recording, recording);
    if (code != expected)
        std::cerr << "Linked Watch synthetic refusal: expected=" << expected << " actual=" << code << '\n';
    require (code == expected, "closed and BLIND are not interchangeable");
}
}
#endif
