#pragma once
// Applies only to an isolated synthetic editor, never to an audio callback.
#if JUCE_MAC && defined(KIRIN_HYPHA_WATCH_REQUEST_V1)
namespace hypha::tests::watch_record_fixture
{
struct HostFlag
{
    using Type = std::atomic<bool> KirinHyphaProcessorBase::*;
    friend Type access (HostFlag);
};
template <class Tag, typename Tag::Type Member> struct Access
{
    friend typename Tag::Type access (Tag) { return Member; }
};
template struct Access<HostFlag, &KirinHyphaProcessorBase::lastHostRecording>;

template <typename Action>
void withHostRecording (KirinHyphaProcessorBase& processor, bool recording, Action action)
{
    if (!recording) { action(); return; }
    auto& flag = processor.*access (HostFlag {});
    const auto saved = flag.exchange (true);
    action();
    flag.store (saved);
}

inline void setLevel (juce::DynamicObject& record)
{
    record.setProperty ("view", juce::JSON::parse (R"({"domain":"level","page":"summary","target":"absolute","time_range":null})"));
}

template <typename View, typename ReadView, typename CheckRefusal, typename Require>
void verify (const View& base, const juce::var& wire, ReadView actual, CheckRefusal refuse, Require require)
{
    const auto seq = wire["view"]["seq"];
    require (!seq.isVoid() && actual() == base, "an existing local view before the synthetic host Record observation");
    refuse ("00000000-0000-4000-8000-000000000340", "busy_keep", true);
    require (actual() == base && wire["view"]["seq"] == seq, "the same view and sequence remain during Record");
}
}
#endif
