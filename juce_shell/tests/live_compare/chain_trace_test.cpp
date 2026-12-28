#undef NDEBUG // the checks below must also run in a Release build
#include "../../src/chain_trace/ChainTraceWriter.h"
#include "../host_clock_diagnostic/ChainTraceFixture.h"
#include "../host_clock_diagnostic/IdentityAudit.h"
#include <cstdlib>
#include <iostream>
#include <set>
#include <sstream>
#include <thread>

static thread_local bool rt = false;
static std::atomic<unsigned> allocations { 0 };
void* operator new (std::size_t n)
{
    if (rt) allocations.fetch_add (1);
    if (auto* p = std::malloc (n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return ::operator new (n); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
static void require (bool ok) { if (!ok) std::abort(); }
#define assert(expression) require (expression)

static void environment (const char* value)
{
   #if defined (_WIN32)
    _putenv_s ("KIRIN_HYPHA_CHAIN_TRACE_DIR", value);
   #else
    setenv ("KIRIN_HYPHA_CHAIN_TRACE_DIR", value, 1);
   #endif
}

static void writer (const std::filesystem::path& parent)
{
    using hypha::chain_trace::Recorder;
    environment (""); assert (!Recorder::fromEnvironment());
    environment ("relative-folder"); assert (!Recorder::fromEnvironment());
    environment ((parent / "missing").string().c_str()); assert (!Recorder::fromEnvironment());
    std::filesystem::create_directories (parent);
    std::set<std::filesystem::path> earlier; // a reused build folder keeps sessions written by older builds
    for (const auto& entry : std::filesystem::directory_iterator (parent)) earlier.insert (entry.path());
    environment (parent.string().c_str());
    auto recorder = Recorder::fromEnvironment(); assert (recorder != nullptr);
    float left[] { 1, -0.0f, 0.125f, -0.5f }, right[] { -1, 0, 0.25f, 0.5f };
    const float* input[] { left, right };
    rt = true;
    auto* r = recorder->begin (input, 2, 4); assert (r != nullptr);
    r->role = 0; r->rate = 48000; r->precisionBits = 64; r->host.hasPosition = true;
    hypha::chain_trace::observeNamedSelection (*r, (std::uint64_t (42) << 32) | 1u);
    hypha::chain_trace::acceptNamedSelection (*r, true);
    hypha::chain_trace::VersionTraceProbe v;
    v.observe (1); v.observe (2); v.observe (3);
    v.publishCapture (13, 192000);
    v.publishSearch (hypha::chain_trace::VersionSearch::first, hypha::chain_trace::SearchState::requested);
    v.publishSearch (hypha::chain_trace::VersionSearch::first, hypha::chain_trace::SearchState::launchFailed);
    v.publishSearch (hypha::chain_trace::VersionSearch::staged, hypha::chain_trace::SearchState::requested);
    v.publishSearch (hypha::chain_trace::VersionSearch::staged, hypha::chain_trace::SearchState::launched);
    r->referenceV = { true, true, 2, v.captureStatus, 42, 13, v.accepted, v.dropped, v.capture.load(), v.search.load() };
    recorder->finish (input);
    assert (recorder->begin (input, 2, 8193) == nullptr);
    recorder->finish (input);
    rt = false;
    recorder.reset();
    bool checked = false;
    for (const auto& entry : std::filesystem::directory_iterator (parent))
    {
        const auto metaPath = entry.path() / "blocks.jsonl";
        if (earlier.count (entry.path()) != 0 || !std::filesystem::exists (metaPath)) continue;
        std::ifstream file (metaPath); const std::string text ((std::istreambuf_iterator<char> (file)), {});
        assert (text.find ("\"dropped\":1") != std::string::npos);
        assert (text.find ("\"precisionBits\":64") != std::string::npos);
        assert (text.find ("\"selectionCommand\":\"180388626433\"") != std::string::npos);
        assert (text.find ("\"selectionAccepted\":true") != std::string::npos);
        for (const auto* key : { "\"chosen\":true", "\"demand\":2", "\"selection\":\"42\"", "\"continuity\":\"13\"", "\"captureStatus\":3", "\"accepted\":\"1\"", "\"dropped\":\"1\"", "\"captureContinuity\":\"13\"", "\"captureFrames\":192000", "\"searchAttempt\":\"2\"", "\"searchBranch\":2", "\"searchState\":2" })
            assert (text.find (key) != std::string::npos);
        std::ifstream pcm (entry.path() / "audio.f32", std::ios::binary);
        float observed[16] {}; pcm.read (reinterpret_cast<char*> (observed), sizeof (observed));
        assert (pcm.gcount() == sizeof (observed));
        assert (std::memcmp (left, observed, sizeof (left)) == 0);
        assert (std::memcmp (right, observed + 4, sizeof (right)) == 0);
        assert (std::memcmp (observed, observed + 8, sizeof (float) * 8) == 0);
        checked = true;
    }
    assert (checked && allocations.load() == 0);
    environment ("");
    std::cout << "writer: opt-in, path refusal, exact PCM, drop footer, zero RT allocation PASS\n";
}

static void concurrentQueue()
{
    auto queue = std::make_unique<hypha::chain_trace::Queue<2>>();
    std::thread consumer ([&] {
        for (unsigned i = 1; i <= 10000; ++i)
        {
            const hypha::chain_trace::Row* r;
            while ((r = queue->front()) == nullptr) std::this_thread::yield();
            assert (r->serial == i && r->pcm[0][0] == static_cast<float> (i));
            queue->pop();
        }
    });
    for (unsigned i = 1; i <= 10000; ++i)
    {
        hypha::chain_trace::Row* r;
        while ((r = queue->begin (1, 1)) == nullptr) std::this_thread::yield();
        r->serial = i; r->pcm[0][0] = static_cast<float> (i); queue->publish();
    }
    consumer.join();
    std::cout << "concurrent queue: 10000 ordered immutable blocks PASS\n";
}

static void fixture()
{
    auto delay = std::make_unique<hypha::chain_trace_fixture::Delay>();
    hypha::chain_trace_fixture::Source source;
    std::array<float, 32> l {}, r {};
    float* io[] {l.data(), r.data()};
    source.process (io, 2, 32, false); assert (l[0] == 0 && r[31] == 0);
    source.process (io, 2, 32, true);
    auto copy = l;
    delay->process (io, 2, 32, 0); assert (copy == l);
    source.process (io, 2, 32, true);
    delay->process (io, 2, 32, 16);
    auto audit = hypha::clock_diagnostic::IdentityAudit::inspect (l.data(), r.data(), 32);
    assert (audit.errors == 0 && audit.first == 17 && audit.last == 48);
    source.process (io, 2, 32, true); delay->process (io, 2, 32, 0);
    audit = hypha::clock_diagnostic::IdentityAudit::inspect (l.data(), r.data(), 32);
    assert (audit.errors == 0 && audit.first == 65);
    delay->reset();
    delay->process (io, 2, 32, hypha::chain_trace_fixture::Delay::maximum);
    assert (l[0] == 0 && r[31] == 0);
    source.process (io, 1, 32, true); assert (l[0] * 536870912.0f == 97);
    std::cout << "fixture: arming, unity, changed delay, max delay, mono identity PASS\n";
}

int main (int argc, char** argv)
{
    hypha::chain_trace::Row selectionRow;
    selectionRow.entryNanos = hypha::live_compare::callbackWallNanos();
    rt = true;
    hypha::chain_trace::observeNamedSelection (selectionRow, (std::uint64_t (7) << 32) | 1u);
    assert (selectionRow.selectionSeen && ! selectionRow.selectionAccepted && selectionRow.selectionAcceptedNanos == 0);
    hypha::chain_trace::acceptNamedSelection (selectionRow, true);
    rt = false;
    selectionRow.exitNanos = hypha::live_compare::callbackWallNanos();
    assert (selectionRow.selectionSeen && selectionRow.selectionAccepted
        && selectionRow.selectionReadNanos <= selectionRow.selectionAcceptedNanos
        && selectionRow.entryNanos <= selectionRow.selectionAcceptedNanos
        && selectionRow.selectionAcceptedNanos <= selectionRow.exitNanos && allocations.load() == 0);
    std::ostringstream selectionJson;
    hypha::chain_trace::rowJson (selectionJson, selectionRow, 0);
    assert (selectionJson.str().find ("referenceV") == std::string::npos);
    for (const auto* key : { "\"selectionCommand\"", "\"selectionReadNanos\"",
                             "\"selectionAcceptedNanos\"", "\"selectionAccepted\"" })
        if (selectionJson.str().find (key) == std::string::npos)
        {
            std::cerr << "selection callback timing missing from trace: " << key << '\n';
            return EXIT_FAILURE;
        }
    hypha::chain_trace::observeNamedSelection (selectionRow, (std::uint64_t (8) << 32) | 2u);
    hypha::chain_trace::acceptNamedSelection (selectionRow, true);
    assert (! selectionRow.selectionAccepted && selectionRow.selectionAcceptedNanos == 0);
    hypha::chain_trace::observeNamedSelection (selectionRow, (std::uint64_t (9) << 32) | 1u);
    hypha::chain_trace::acceptNamedSelection (selectionRow, false);
    assert (! selectionRow.selectionAccepted && selectionRow.selectionAcceptedNanos == 0);
    auto queue = std::make_unique<hypha::chain_trace::Queue<2>>();
    auto* first = queue->begin (4, 2);
    assert (first != nullptr);
    first->serial = 1;
    assert (queue->front() == nullptr); // Unpublished input must not reach the writer.
    queue->publish();
    auto* second = queue->begin (4, 1);
    assert (second != nullptr);
    second->serial = 2;
    queue->publish();
    assert (queue->begin (4, 2) == nullptr); // Full: never overwrite unread PCM.
    assert (queue->front()->serial == 1);
    queue->pop();
    assert (queue->front()->serial == 2);
    queue->pop();
    assert (queue->front() == nullptr);
    assert (queue->begin (0, 2) == nullptr);
    assert (queue->begin (8193, 2) == nullptr);
    assert (queue->begin (4, 3) == nullptr);
    assert (queue->begin (8192, 1) != nullptr);
    queue->publish();
    queue->pop();
    std::cout << "chain trace queue: 8 checks PASS\n";
    concurrentQueue(); fixture();
    if (argc == 2) writer (std::filesystem::absolute (argv[1]));
}
