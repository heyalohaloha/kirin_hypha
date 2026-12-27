// Compiled only into development tests and the test-enabled VST3 wrapper.
#if defined(_WIN32)
 #include <process.h>
 #define RECEIPT_PROBE_EXPORT extern "C" __declspec (dllexport)
#else
 #include <unistd.h>
 #define RECEIPT_PROBE_EXPORT extern "C" __attribute__ ((visibility ("default")))
#endif

#if defined(KIRIN_RECEIPT_PIN_PROBE_ONLY)
 #include "../src/reference_audition/ReferenceReceiptModuleLifetime.h"
RECEIPT_PROBE_EXPORT bool retainReceiptProbeModule();
RECEIPT_PROBE_EXPORT bool retainReceiptProbeModule()
{
    return hypha::reference_audition::receipt_detail::retainModule();
}
#else
 #include "../src/reference_audition/ReferenceRuntimeV2Controller.h"
 #include "KirinLibraryFixture.h"
 #include <cstdio>

namespace hypha::tests::receipt_plugin
{
static void traceProbe (const char* stage)
{
    std::fprintf (stderr, "receipt POST probe: %s\n", stage);
    std::fflush (stderr);
}

using Runtime = reference_audition::RuntimeV2Controller;
using Writer = reference_audition::LibraryReceivedWriter;
struct WriterTag {};
Writer& writerFor (Runtime&, WriterTag);
template <auto Member> struct WriterAccess
{
    friend Writer& writerFor (Runtime& runtime, WriterTag) { return runtime.*Member; }
};
template struct WriterAccess<&Runtime::libraryReceivedWriter>;
struct CompletionTag {};
std::shared_future<bool> completionFor (Writer&, CompletionTag);
template <auto Member> struct CompletionAccess
{
    friend std::shared_future<bool> completionFor (Writer& writer, CompletionTag) { return writer.*Member; }
};
template struct CompletionAccess<&Writer::running>;
struct Probe
{
    std::unique_ptr<Runtime> runtime;
    std::shared_future<bool> completion;
};
}

RECEIPT_PROBE_EXPORT void checkReceiptProbeStrings (void (*) (const void*, const void*));
RECEIPT_PROBE_EXPORT void* startReceiptControllerProbe (const char*, bool (*) (void*, const char*, const char*), void*);
RECEIPT_PROBE_EXPORT bool destroyReceiptControllerProbe (void*);
RECEIPT_PROBE_EXPORT bool finishReceiptControllerProbe (void*);

// Reproduce retarget's missing key without any file IO. Compare borrowed addresses
// while both strings are alive, before ~String could free a foreign empty holder.
RECEIPT_PROBE_EXPORT void checkReceiptProbeStrings (void (*check) (const void*, const void*))
{
    const juce::String localEmpty;
    const juce::DynamicObject object;
    const auto missing = object.getProperty ("sha256").toString();
    check (localEmpty.getCharPointer().getAddress(), missing.getCharPointer().getAddress());
}

RECEIPT_PROBE_EXPORT void* startReceiptControllerProbe (
    const char* sandbox, bool (*store) (void*, const char*, const char*), void* context)
{
    using namespace hypha::tests::receipt_plugin;
    traceProbe ("copying library");
    const juce::File destination (sandbox);
    const auto source = juce::File (KIRIN_REFERENCE_FIXTURE_DIR).getChildFile ("kirin_os_library_abcv");
    std::fprintf (stderr, "receipt fixture source=%s directory=%d destination=%s directory=%d writable=%d target_exists=%d\n",
                  source.getFullPathName().toRawUTF8(), source.isDirectory(), sandbox, destination.isDirectory(),
                  destination.hasWriteAccess(), destination.getChildFile ("library").exists());
    std::fflush (stderr);
    juce::File root;
    try { root = kirin_library_fixture::copy (destination, "library", traceProbe); }
    catch (const std::exception& error)
    {
        std::fprintf (stderr, "receipt fixture exception: %s\n", error.what());
        std::fflush (stderr);
        return nullptr;
    }
    if (root == juce::File()) return nullptr;
    traceProbe ("constructing runtime");
    auto probe = std::make_unique<Probe>();
    probe->runtime = std::make_unique<Runtime> (root, Runtime::SelectionGate {}, false,
        [store, context] (const juce::File& file, const juce::String& text)
        { return store (context, file.getFullPathName().toRawUTF8(), text.toRawUTF8()); });
    traceProbe ("enabling receipt and configuring runtime");
    probe->runtime->reportLibraryReceived();
    hypha::reference_audition::RuntimeIdentity identity;
    identity.library = true;
    identity.runtimeInstanceId = "12345678-1234-4234-8234-123456789abc";
   #if defined(_WIN32)
    identity.hostProcessId = static_cast<std::uint32_t> (::_getpid());
   #else
    identity.hostProcessId = static_cast<std::uint32_t> (::getpid());
   #endif
    identity.hyphaVersion = "1.1.55";
    probe->runtime->configure (identity, 48000, 2);
    return probe.release();
}

RECEIPT_PROBE_EXPORT bool destroyReceiptControllerProbe (void* opaque)
{
    using namespace hypha::tests::receipt_plugin;
    auto& probe = *static_cast<Probe*> (opaque);
    traceProbe ("stopping worker");
    if (! ((juce::Thread&) *probe.runtime).stopThread (5000)) return false;
    traceProbe ("worker stopped, retaining completion");
    probe.completion = completionFor (writerFor (*probe.runtime, {}), {});
    traceProbe ("destroying runtime");
    probe.runtime.reset();
    return probe.completion.valid();
}

RECEIPT_PROBE_EXPORT bool finishReceiptControllerProbe (void* opaque)
{
    using namespace hypha::tests::receipt_plugin;
    const std::unique_ptr<Probe> probe (static_cast<Probe*> (opaque));
    return probe->completion.valid() && probe->completion.get();
}
#endif

#undef RECEIPT_PROBE_EXPORT
