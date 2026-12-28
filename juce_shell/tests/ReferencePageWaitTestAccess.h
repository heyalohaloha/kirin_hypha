#pragma once
#include "ReferenceManualService.h"

namespace hypha::tests::reference_control
{
struct CurrentPagesTag {};
reference_audition::AudioPages& currentPagesFor (Runtime&, CurrentPagesTag);
template <auto Current> struct CurrentPagesAccess
{
    friend reference_audition::AudioPages& currentPagesFor (Runtime& r, CurrentPagesTag)
    { return (r.*Current)(); }
};
template struct CurrentPagesAccess<&Runtime::currentPages>;

struct RetirePagesTag {};
bool retirePagesFor (reference_audition::AudioPages&, RetirePagesTag);
template <auto Retire> struct RetirePagesAccess
{
    friend bool retirePagesFor (reference_audition::AudioPages& p, RetirePagesTag)
    { return (p.*Retire)(); }
};
template struct RetirePagesAccess<&reference_audition::AudioPages::retirePages>;

struct ReaderLockTag {};
juce::CriticalSection& readerLockFor (reference_audition::AudioPages&, ReaderLockTag);
template <auto Lock> struct ReaderLockAccess
{
    friend juce::CriticalSection& readerLockFor (reference_audition::AudioPages& p, ReaderLockTag) { return p.*Lock; }
};
template struct ReaderLockAccess<&reference_audition::AudioPages::readerLock>;

// While the page worker holds its reader lock, a snapshot reads the Version as not ready for that
// instant. Wait for the worker to let go and read again, bounded and without sleeping. A Version
// that is really not ready still comes back not ready.
inline reference_audition::Snapshot settledVersionSnapshot (Comparison& c)
{
    auto state = c.snapshot();
    for (int n = 0; n < 200 && ! state.versionReady; ++n)
    {
        { const juce::ScopedLock reader (readerLockFor (currentPagesFor (roleFor (c, { 1 }), {}), {})); }
        state = c.snapshot();
    }
    return state;
}

inline void stopPageRefill (reference_audition::AudioPages& p)
{
    if (! ((juce::Thread&) p).stopThread (-1))
        throw std::runtime_error ("Reference page refill did not stop");
}
}
