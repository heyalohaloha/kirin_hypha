#pragma once
namespace hypha
{
// Optional synchronous notification before a selected path writes into the host buffer.
struct BeforeAudioWrite {
    void* context = nullptr;
    void (*call)(void*) = nullptr;
    void operator()() const noexcept { if (call) call(context); }
};
}
