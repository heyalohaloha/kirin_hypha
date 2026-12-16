#include "../PluginProcessor.h"
#include "HyphaBuildIdentity.h"
#include "../AtomicFile.h"
#include <array>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <memory>
#if JUCE_WINDOWS
 #include <process.h>
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shlobj.h>
#else
 #include <unistd.h>
 #include <pwd.h>
#endif

namespace hypha::u07q
{
namespace
{
Word now() { return live_compare::callbackWallNanos(); }
// Only the existing operator input remains in Documents. Never create it.
juce::File pinFile()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Kirin Hypha U07Q/pin.json");
}

// Control / writer thread only. A missing local directory must not redirect
// evidence or clock traces to Documents, roaming data or the working directory.
bool localChild (const juce::File& file)
{
    namespace guard = storage::write_guard;
    if (file == juce::File {} || ! guard::permitMutation (file)) return false;
    const auto path = guard::detail::pathOf (file);
    return path.is_absolute() && guard::detail::safeChildren (path.root_path(), path);
}

juce::File evidenceRoot()
{
    juce::File base;
   #if JUCE_WINDOWS
    const auto env = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (env.isEmpty() || ! juce::File::isAbsolutePath (env)) return {};
    PWSTR known = nullptr;
    const auto result = ::SHGetKnownFolderPath (FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &known);
    const std::unique_ptr<wchar_t, decltype (&::CoTaskMemFree)> release (known, &::CoTaskMemFree);
    if (FAILED (result) || ! known || ! env.equalsIgnoreCase (juce::String (known))) return {};
    base = juce::File (env);
    const auto root = storage::write_guard::detail::pathOf (base).root_path();
    if (root.empty() || ::GetDriveTypeW (root.c_str()) != DRIVE_FIXED) return {};
   #elif JUCE_MAC
    std::array<char, 16384> buffer {};
    struct passwd account {};
    struct passwd* result = nullptr;
    if (getpwuid_r (getuid(), &account, buffer.data(), buffer.size(), &result) != 0
        || ! result || ! account.pw_dir || ! juce::File::isAbsolutePath (account.pw_dir)) return {};
    base = juce::File (account.pw_dir).getChildFile ("Library/Application Support");
   #else
    return {};
   #endif
    const auto path = base.getFullPathName().replaceCharacter ('\\', '/');
    if (path.containsIgnoreCase ("/OneDrive") || path.containsIgnoreCase ("/Mobile Documents/")
        || path.containsIgnoreCase ("/CloudStorage/") || path.containsIgnoreCase ("/iCloud Drive/")) return {};
    const auto dir = base.getChildFile ("Kirin Hypha U07Q");
    if (! localChild (dir) || ! base.isDirectory() || dir.createDirectory().failed()
        || ! localChild (dir) || ! dir.isDirectory()) return {};
    return dir;
}
juce::var row (const Participant& p, Format f, int buffer)
{
    auto* data = new juce::DynamicObject();
    juce::var result (data);
    data->setProperty ("os_build", juce::String (p.os));
    data->setProperty ("architecture", juce::String (p.arch));
    data->setProperty ("executable", juce::String (p.executable));
    data->setProperty ("host_version", juce::String (p.version));
    data->setProperty ("wrapper", int (f.wrapper));
    data->setProperty ("rate_hz", int (f.rate));
    data->setProperty ("buffer_frames", buffer);
    data->setProperty ("frames", int (f.frames));
    data->setProperty ("channels", int (f.channels));
    data->setProperty ("precision", int (f.precision));
    return result;
}
bool writeJson (const juce::File& file, const juce::var& value)
{
    return storage::writeText (file, juce::JSON::toString (value), false, false, "\n");
}

// This is the JUCE VST3 wrapper's PositionInfo for the same callback.
// Its system timestamp is optional. Never substitute the callback wall time.
bool hostTime (const void* owner, const HostProcessClock& clock, Word& ns) noexcept
{
    static_assert (std::atomic<juce::AudioPlayHead*>::is_always_lock_free);
    const auto* ph = static_cast<const KirinHyphaProcessorBase*> (owner)->getPlayHead();
    if (ph && clock.hasPosition && clock.clockSource == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE)
        if (const auto pos = ph->getPosition())
        {
            const auto project = pos->getTimeInSamples();
            const auto system = pos->getHostTimeNs();
            if (project && *project == clock.positionSamples && pos->getIsPlaying() == clock.playing && system)
            {
                ns = *system;
                return true;
            }
        }
    return false;
}

void writeClock (PassiveTrace& trace, bool postSide)
{
    const auto folder = evidenceRoot();
    if (folder == juce::File {}) return;
    const auto target = folder.getChildFile (postSide ? "u07q-clock-POST.csv" : "u07q-clock-PRE.csv");
    if (! localChild (target)) return;
    const auto path = target.getFullPathName();
    // Exclusive creation: a stale file or another instance must not be mixed in.
   #if JUCE_WINDOWS
    std::FILE* fd = nullptr;
    if (::_wfopen_s (&fd, path.toWideCharPointer(), L"wbx") != 0) return;
   #else
    auto* fd = std::fopen (path.toRawUTF8(), "wbx");
   #endif
    if (! fd) return;
    const std::unique_ptr<std::FILE, decltype (&std::fclose)> file (fd, std::fclose);
    if (std::fputs ("kind,seq,gap,dropped,local_frames,block_frames,callback_ns,host_ns,"
                    "host_valid,rate_hz,prepare_epoch,project_samples,project_valid,playing,thread_id\n", fd) < 0
        || std::fflush (fd) != 0) return;
    ClockRing<PassiveTrace::capacity>::Row row {};
    for (;;)
    {
        const bool last = trace.done.load();
        for (std::size_t i = 0; i < PassiveTrace::capacity && trace.ring.take (row); ++i)
        {
            if (std::fprintf (fd, "block,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                             ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%d,%" PRIu64 ",%" PRIu64
                             ",%" PRId64 ",%d,%d,%" PRIu64 "\n", row.number, row.gap, row.dropped, row.local,
                             row.length, row.callback, row.host, int (row.hasHost), row.rate,
                             row.epoch, row.project, int (row.hasPosition), int (row.playing), row.worker) < 0) return;
        }
        if (last) break; // destructor after the last callback: drain the retained suffix
        if (std::fflush (fd) != 0) return;
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
    }
    std::fprintf (fd, "%s,%" PRIu64 ",0,%" PRIu64 ",,,,,,,,,,,\n",
                  trace.cancelled.load() ? "cancelled" : "end", row.number, row.dropped);
}

// Explicit Prepare can inspect the four callbacks of a pinned VST3 pair.
// These relative frames are only coordinates for matching a marker in the
// same observation. Order alone supplies neither a marker nor a render clock.
juce::String beginStudy (Registry& r, Participant* const* roles, const Participant& origin)
{
    static constexpr unsigned chain[] { pre, tapA, post, tapB };
    std::array<Format, 4> shapes {};
    for (unsigned k = 0; k < shapes.size(); ++k)
    {
        auto* p = roles[chain[k]];
        Word render {};
        Passive::AuxReport aux {};
        if (! p || ! p->idle || p->assigned || p->current.hasStorage() || p->id.empty()
            || ! p->passive.study.available() || p->os != origin.os || p->version != origin.version
            || p->arch != origin.arch || p->executable != origin.executable
            || ! p->passive.read (shapes[k], now(), render, &aux) || shapes[k].wrapper != 2
            || ! shapes[k].same (shapes[0]) || ! aux.missing || aux.valid
            || (aux.source != AuxiliaryClockSource::unavailable
                && aux.source != AuxiliaryClockSource::vst3Continuous))
            return "U07Q | STATE UNKNOWN: four roles or mixed clock";
        for (unsigned j = 0; j < k; ++j)
            if (roles[chain[j]]->id == p->id) return "U07Q | STATE UNKNOWN: repeated identity";
    }
    if (r.serial == UINT64_MAX) return "U07Q | STATE UNKNOWN: trial";
    const auto id = ++r.serial, since = now();
    for (unsigned k = 0; k < shapes.size(); ++k)
        roles[chain[k]]->passive.study.open (id, k, shapes[k], since);
    return "U07Q | STATE UNKNOWN: observing order only";
}

// Registry lock held on the control thread. No lifetime is extended by a
// diagnostic; disappearance, reprepare or reassignment voids the whole group.
void releaseStudy (Registry& r, Word id)
{
    if (id)
        for (auto* p : r.participants)
            if (p->passive.study.id == id) p->passive.study.release();
}

void invalidateStudy (Registry& r, Participant& p)
{
    // If a tap or PRE vanishes, the POST must still see an incomplete set.
    if (p.side.load() == post) releaseStudy (r, p.passive.study.id);
    else p.passive.study.release();
}

juce::String inspectStudy (Registry& r, Participant& observer, Word time, bool samePair)
{
    const auto& study = observer.passive.study;
    const auto id = study.id;
    if (samePair && time >= study.since && time - study.since < 750000000) return {};
    StoppedOrder::Chain blocks {};
    static constexpr unsigned chain[] { pre, tapA, post, tapB };
    for (auto* p : r.participants)
    {
        auto& probe = p->passive.study;
        if (probe.id != id) continue;
        probe.close();
        if (probe.role >= blocks.size() || blocks[probe.role] || p->side.load() != chain[probe.role]
            || ! p->idle || p->assigned || p->current.hasStorage()) samePair = false;
        else blocks[probe.role] = &probe;
    }
    StoppedOrder::RelativeSpan span;
    const auto* why = samePair ? StoppedOrder::check (blocks, id, time, &span) : "binding changed";
    releaseStudy (r, id);
    if (why) return juce::String ("U07Q | STATE UNKNOWN: ") + why;
    return juce::String ("U07Q | STATE UNKNOWN: no sample origin (") + juce::String (span.closed) + " ordered)";
}

void serviceClock (Participant& p, const KirinHyphaProcessorBase& processor, bool postSide)
{
    auto& passive = p.passive;
    if (passive.trace)
    {
        if (p.assigned || p.side.load() != (postSide ? post : pre))
        {
            passive.tracing.store (false);
            passive.trace->cancelled.store (true);
        }
        return;
    }
    if (passive.checked || p.executable.empty()) return;
    Format f;
    Word unused {};
    if (! passive.read (f, now(), unused)) return;
    passive.checked = true;
    if ((p.executable != "REAPER" && p.executable != "reaper") || p.assigned
        || p.side.load() != (postSide ? post : pre)
        || f.wrapper != 2
        || juce::SystemStats::getEnvironmentVariable ("KIRIN_U07Q_REAPER_D", {}) != "1") return;
    try
    {
        auto trace = std::make_unique<PassiveTrace>();
        trace->processor = &processor;
        trace->readTime = hostTime;
        trace->writer = std::thread ([target = trace.get(), postSide] {
            try { writeClock (*target, postSide); }
            catch (...) {} // No valid end record: discard this diagnostic, not the session.
        });
        passive.trace = std::move (trace);
        passive.tracing.store (true);
    }
    catch (...) {} // diagnostics are optional and must not affect qualification
}
}
Controller::~Controller()
{
    if (! registered) return;
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
    invalidateStudy (r, self);
    if (auto run = self.assigned; run && ! run->finished)
    {
        run->abort();
        run->exchange->revoke (receipts::Producer::pre, 1);
        if (self.side.load() == post) run->finished = true;
    }
    r.participants.erase (std::remove (r.participants.begin(), r.participants.end(), &self), r.participants.end());
}

juce::String Controller::action (KirinHyphaProcessorBase& processor, int choice)
{
    if (! ensureBridge()) return "U07Q | Bridge unavailable";
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
    // Report the actual verdict of 703 without changing message (live state).
    const auto refusal = [choice] (const char* reason) {
        return juce::String (choice == 703 ? "U07Q | 703 NO: " : "U07Q | ") + reason;
    };
    if (! registered || self.assigned || reserved() || pending.valid() || self.passive.study.id)
        return refusal ("Busy");
    if (! processor.isPostRole())
    {
        self.side.store (choice == 701 ? tapA : choice == 702 ? tapB : pre);
        self.invalidations.fetch_add (1);
        self.positive.store (0);
        return message = choice == 701 ? "U07Q | Passive A" : choice == 702 ? "U07Q | Passive B" : "U07Q | PRE";
    }
    const auto time = now();
    if (revision.load() != seen || self.version.empty()) return refusal ("No current host identity");
    Format shapes[count] {};
    Word render[count] {};
    const char* stale = nullptr;
    if (! self.passive.read (shapes[post], time, render[post], nullptr, &stale))
        return juce::String (refusal ("No fresh callback: ")) + stale;
    const auto folder = evidenceRoot();
    if (folder == juce::File {}) return refusal ("Local evidence unavailable");
    if (choice == 703)
    {
        session.reset();
        stage = 0;
        auto data = row (self, shapes[post], 0);
        confirmation = juce::Uuid().toString();
        data.getDynamicObject()->setProperty ("confirmation", confirmation);
        data.getDynamicObject()->setProperty ("tone", false);
        data.getDynamicObject()->setProperty ("peak_dbfs", -20);
        const auto observed = folder.getChildFile ("observed.json");
        return localChild (observed) && writeJson (observed, data)
            ? juce::String ("U07Q | 703 OK: observed.json saved") : refusal ("Write failed");
    }
    if (choice != 704 || stage >= 7) return "U07Q | Check pair or output";
    // A failed explicit Prepare must not leave a reusable partial series,
    // even if the caller subsequently restores the earlier pin or pair.
    struct Attempt
    {
        Owner& owner;
        unsigned& step;
        Word& base;
        bool retained = false;
        ~Attempt() { if (! retained) { owner.reset(); step = 0; base = 0; } }
    } attempt { session, stage, nextBase };
    if (processor.outputStates() != 0
        || ! processor.localBlindPairBinding (pair)) return "U07Q | Check pair or output";
    Participant* roles[count] { nullptr, &self, nullptr, nullptr };
    for (auto* p : r.participants)
    {
        const auto side = p->side.load();
        if (side == post || (side == pre && p->id != pair.preInstanceId)) continue;
        if (roles[side]) return "U07Q | Duplicate instance";
        roles[side] = p;
    }
    const auto file = pinFile();
    if (! file.existsAsFile() || file.getSize() > 16384) return "U07Q | Check pin.json";
    const auto pin = juce::JSON::parse (file);
    if (! pin.isObject() || ! pin["buffer_frames"].isInt() || ! pin["tone"].isBool())
        return "U07Q | Incomplete pin";
    if (confirmation.isEmpty() || pin["confirmation"].toString() != confirmation)
        return "U07Q | Save current settings and confirm DAW buffer";
    const int buffer = pin["buffer_frames"];
    if (buffer <= 0 || buffer > 4096) return "U07Q | Confirm DAW buffer";
    auto* data = new juce::DynamicObject();
    request = juce::var (data);
    data->setProperty ("pin", pin);
    data->setProperty ("tone", pin["tone"]);
    data->setProperty ("peak_dbfs", pin["peak_dbfs"]);
    data->setProperty ("project", juce::String (pair.projectHash));
    data->setProperty ("pair_generation", juce::String (juce::uint64 (pair.generation)));
    data->setProperty ("commit", HYPHA_SOURCE_COMMIT);
    data->setProperty ("source", HYPHA_SOURCE_STATE);
    data->setProperty ("buffer_source", "operator-confirmed DAW setting");
    const char* names[] { "pre", "post", "tap_a", "tap_b" };
    Word invalidations[count] {};
    const bool relative = render[post] == UINT64_MAX && shapes[post].wrapper == 2 && pair.valid()
        && (self.executable == "REAPER" || self.executable == "reaper" || self.executable == "Cubase 16");
    data->setProperty ("clock_source", int (relative ? KIRIN_HYPHA_CLOCK_STOPPED_PAIR
                                                    : KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE));
    for (unsigned i = 0; i < count; ++i)
    {
        auto* p = roles[i];
        // Keep short-circuit evaluation and the single clock read in the
        // original order. Only the first failing role/reason is displayed.
        Passive::AuxReport aux {};
        const char* reason = ! p ? "not joined"
            : ! p->idle ? "not idle"
            : p->passive.study.id ? "observing order"
            : p->assigned ? "already assigned"
            : p->current.hasStorage() ? "busy"
            : p->id.empty() ? "no id"
            : ! p->passive.read (shapes[i], now(), render[i], &aux) ? "no native clock: stale"
            : relative != aux.missing || (relative && (aux.valid
                || (aux.source != AuxiliaryClockSource::unavailable
                    && aux.source != AuxiliaryClockSource::vst3Continuous))) ? "mixed or invalid clock"
            : ! shapes[post].same (shapes[i]) ? "shape differs from post"
            : p->os != self.os || p->version != self.version
              || p->executable != self.executable || p->arch != self.arch ? "build differs" : nullptr;
        if (reason != nullptr)
        {
            message = juce::String ("U07Q | ") + names[i] + ": " + reason;
            if (aux.missing)
                message << auxiliaryClockName (aux.source) << (aux.valid ? " valid" : " invalid")
                        << (aux.inRange ? " in-range" : " out-of-range");
            return message;
        }
        for (unsigned k = 0; k < i; ++k)
            if (roles[k]->id == p->id) return "U07Q | Repeated identity";
        invalidations[i] = p->invalidations.load();
        const auto positive = p->positive.load();
        const auto checkedAt = now();
        if (i >= tapA && (! positive || positive > checkedAt || checkedAt - positive > 600000000000ULL))
        {
            // Preserve the passive diagnostic, never promote its closed span.
            if (relative && ! session && ! stage)
                return message = beginStudy (r, roles, self);
            return "U07Q | Check A/B positive controls";
        }
        const juce::String name (names[i]);
        data->setProperty (name, row (*p, shapes[i], buffer));
        if (relative)
        {
            data->setProperty (name + "_instance", juce::String (juce::uint64 (p->incarnation)));
            data->setProperty (name + "_revision", juce::String (juce::uint64 (invalidations[i])));
        }
        if (i >= tapA) data->setProperty (name + "_positive_ns", juce::int64 (positive));
        data->setProperty (name + "_id", juce::String (p->id));
        data->setProperty (name + "_prepare", juce::String (juce::uint64 (shapes[i].epoch)));
    }
    const auto text = juce::JSON::toString (request, true).toStdString();
    // Never manufacture a new series in the middle of a take chain.
    // Reserve one run id now, plus a plan id only for a new preparation.
    if (r.serial > UINT64_MAX - (session ? 1u : 2u)
        || (! session && stage != 0) || (session && (! plan || fixed != text
            || stopGeneration != cancellations.load() || (relative && stage && ! nextBase))))
    {
        return "U07Q | STATE UNKNOWN: series changed; prepare again";
    }
    if (! session)
    {
        plan = ++r.serial;
        stopGeneration = cancellations.load();
        nextBase = 0;
        projectSample = 0;
        fixed = text;
        session.reset (bridgeApi().create (reinterpret_cast<const std::uint8_t*> (text.data()), text.size(),
                                   plan, plan, pair.generation, shapes[pre].epoch, shapes[post].epoch));
        stage = 0;
    }
    if (! session || fixed != text) { session.reset(); return "U07Q | Pin mismatch or new setup"; }
    const auto id = ++r.serial;
   #if JUCE_WINDOWS
    const auto process = static_cast<std::uint32_t> (::_getpid());
   #else
    const auto process = static_cast<std::uint32_t> (::getpid());
   #endif
    directory = folder.getChildFile (juce::Uuid().toString());
    data->setProperty ("prepared_utc", juce::Time::getCurrentTime().toISO8601 (true));
    data->setProperty ("trial", directory.getFileName());
    data->setProperty ("stage", int (stage + 1));
    data->setProperty ("process", juce::int64 (process));
    data->setProperty ("plan", juce::int64 (plan));
    data->setProperty ("run", juce::int64 (id));
    if (relative)
    {
        data->setProperty ("clock", "stopped-relative");
        data->setProperty ("clock_epoch", juce::int64 (plan));
        data->setProperty ("relative_base", juce::int64 (nextBase));
    }
    data->setProperty ("status", "prepared");
    if (! localChild (directory) || directory.exists() || ! directory.createDirectory().wasOk()
        || ! localChild (directory)
        || ! writeJson (directory.getChildFile ("evidence.json"), request)) return "U07Q | Write failed";
    // One immutable series binding; only the run id advances. The relative
    // base is a previously committed boundary, not a reused interval.
    auto run = makeRun (session.get(), { plan, plan, pair.generation, id, plan, plan }, process);
    if (! run) { session.reset(); stage = 0; return "U07Q | Unsupported trial"; }
    if (relative)
    {
        run->relative.ticket = id;
        run->relative.base = nextBase;
        run->relative.project.store (projectSample);
    }
    run->buffer = static_cast<std::uint32_t> (buffer);
    const auto capacity = std::size_t (shapes[post].rate) * 24 * shapes[post].channels;
    run->a.pcm.resize (capacity);
    run->b.pcm.resize (capacity);
    for (unsigned i = 0; i < count; ++i)
        run->expected[i] = shapes[i];
    for (auto* p : roles)
    {
        p->assigned = run;
        if (! p->current.publish (std::make_unique<std::shared_ptr<Run>> (run))) run->abort();
    }
    if (relative) {
        for (unsigned i = 0; i < count; ++i)
            if (const auto seenRevision = roles[i]->invalidations.load(); seenRevision != invalidations[i])
                run->preparationChanged (i, invalidations[i], seenRevision, now());
        run->relative.armed.store (true);
    }
    cursors[0] = {}; cursors[1] = {};
    trace.clear();
    measured = nullptr; samples = 0; measureStart = 0;
    issued = time;
    openedAt = 0;
    savedInterruption = started = false;
    attempt.retained = true;
    const int level = stage == 0 ? -60 : stage == 1 ? -40 : stage == 2 ? -20 : int (pin["peak_dbfs"]);
    return message = "U07Q | Prepared " + juce::String (int (stage + 1)) + "/7  "
        + juce::String (level) + " dBFS";
}

bool Controller::attach (signal_measure::NativeCallback& callback, Run& run)
{
    const bool isPost = self.side.load() == post;
    const auto f = run.expected[isPost ? post : pre];
    auto command = std::make_unique<signal_measure::NativeCommand>();
    command->lifetime = std::make_shared<signal_measure::NativeTrialLifetime>();
    command->lifetime->owner = run.owner;
    command->postSide = isPost;
    command->expectedHost = { juce::String (self.os), juce::String (self.arch),
                              juce::String (self.executable), juce::String (self.version) };
    command->confirmedBufferFrames = run.buffer;
    command->receiptBinding = run.binding;
    command->plan = run.binding.plan;
    command->preparation = run.binding.preparation;
    command->exactPair = run.binding.pair;
    command->nativeReceipts = run.exchange;
    command->receiptWriter = isPost ? 2 : 1;
    command->renderAuthority = std::make_shared<Authority> (isPost, run.binding.clock, run.binding.epoch,
                                                             f, self.assigned, recording, reported);
    auto local = command->lifetime;
    if (! callback.publishPrepared (std::move (command), f.wrapper == 3)) return false;
    lifetime = std::move (local);
    self.publish = &lifetime->publishedTogether;
    return true;
}

bool Controller::ready() const noexcept
{
    auto* run = self.assigned.get();
    const auto tick = now();
    return run && run->ready && ! started && ! run->failed.load()
        && seen == revision.load() && cancellations.load() == stopGeneration
        && (run->relative.ticket ? run->relative.qualified.load() : run->clock.closed.load() != 0)
        && run->a.witnessed (tick, run->expected[post].rate) && run->b.witnessed (tick, run->expected[post].rate);
}

bool Controller::start (KirinHyphaProcessorBase& processor, signal_measure::NativeCallback& callback, Word seq)
{
    if (! bridgeReady()) return false;
    std::lock_guard<std::mutex> guard (registry().lock);
    local_blind::ExactPairBinding current;
    if (! ready() || ! processor.localBlindPairBinding (current) || ! (current == pair)) return false;
    auto& run = *self.assigned;
    request.getDynamicObject()->setProperty ("a_quiet_frames", juce::int64 (run.a.quietFrames.load()));
    request.getDynamicObject()->setProperty ("b_quiet_frames", juce::int64 (run.b.quietFrames.load()));
    openedAt = now();
    run.capture.store (true);
    started = callback.userAction (signal_measure::NativeCallback::UserAction::start, seq);
    if (! started) run.abort();
    return started;
}

bool Controller::drain (Run& run)
{
    for (unsigned side = 0; side < 2; ++side)
    {
        using Read = receipts::Cursor::Read;
        for (int i = 0; i < 64; ++i)
        {
            receipts::Receipt receipt;
            const auto status = cursors[side].next (*run.exchange,
                side == 0 ? receipts::Producer::pre : receipts::Producer::post, side + 1, receipt);
            if (status == Read::unavailable) break;
            if (status != Read::observation || trace.size() >= 100000) return false;
            trace.push_back (receipt);
        }
    }
    return run.exchange->currentBinding (receipts::Producer::post, 2, run.binding);
}

void Controller::monitor (KirinHyphaProcessorBase& processor, Run& run, Word time)
{
    local_blind::ExactPairBinding current;
    if (! processor.localBlindPairBinding (current) || ! (current == pair)) run.abort (3);
    if (cancellations.load() != stopGeneration) run.abort (2, time);
    if (time - issued > 170000000000ULL || (started && time - openedAt > 23000000000ULL)) run.abort (4);
    if (! drain (run)) run.abort (5);
    if (! run.ready)
    {
        Participant* roles[count] {};
        for (auto* p : registry().participants)
            if (p->assigned.get() == &run) roles[p->side.load()] = p;
        if (time - issued > 2000000000 || run.failed.load())
        {
            publicationFailed (run);
            run.finished = true;
            session.reset();
            stage = 0;
            message = "U07Q | Publication failed";
            return;
        }
        if (! roles[pre] || ! roles[pre]->publish || ! self.publish || ! roles[tapA] || ! roles[tapB]) return;
        // No trial publication until a fresh half second of four-role
        // callbacks has closed; the passive diagnostic is not authority.
        if (run.relative.ticket && ! run.relative.qualified.load()) return;
        run.ready = true;
        self.publish->store (true);
        roles[pre]->publish->store (true);
    }
    if (started && run.failed.load() && ! savedInterruption)
    {
        snapshotInterruption (run);
        savedInterruption = true;
    }
    const auto capture = bridgeApi().poll (session.get(), &measured, &samples, &measureStart);
    if (capture == 0) { measured = nullptr; samples = 0; }
    if (capture == 0 || lifetime->detached.load()) run.abort (6);
    if (started && capture == 1 && time - openedAt > 500000000 && ! run.lastWrite.load())
        run.abort (7);
    if (run.failed.load())
    {
        bridgeApi().trial_stop (run.owner.get());
        message = "U07Q | Interrupted. Release after quiet";
    }
    else if (capture == 2) message = "U07Q | Captured. Release after quiet";
    else if (started) message = run.lastWrite.load() ? "U07Q | TEST SIGNAL / tail" : "U07Q | Waiting for mute";
}

void Controller::service (KirinHyphaProcessorBase& processor, signal_measure::NativeCallback& callback)
{
    if (! ensureBridge()) return;
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
    const bool isPost = processor.isPostRole();
    if (! registered)
    {
        self.side.store (isPost ? post : pre);
        if (r.serial == UINT64_MAX) return;
        self.incarnation = ++r.serial;
        r.participants.push_back (&self);
        registered = true;
    }
    serviceClock (self, processor, isPost);
    self.current.collect();
    collectReport();
    const auto time = now();
    const auto generation = revision.load();
    if (generation != seen)
    {
        if (self.passive.study.id)
        {
            invalidateStudy (r, self);
            message = "U07Q | STATE UNKNOWN: reprepare";
        }
        seen = generation;
        if (self.assigned) self.assigned->abort();
        else { session.reset(); stage = 0; }
        self.version.clear();
        confirmation.clear();
    }
    if (! self.assigned)
    {
        const auto currentId = processor.instanceId().toStdString();
        if (self.passive.study.id && currentId != self.id)
        {
            invalidateStudy (r, self);
            message = "U07Q | STATE UNKNOWN: identity changed";
        }
        self.id = currentId;
        Format format;
        Word render = 0;
        self.idle = self.passive.read (format, time, render) && processor.outputStates() == 0;
        if (self.passive.study.id)
        {
            if (! self.idle || ! reported.load() || recording.load())
            {
                invalidateStudy (r, self);
                message = "U07Q | STATE UNKNOWN: transport or output";
            }
            else if (isPost)
            {
                local_blind::ExactPairBinding current;
                const bool same = processor.localBlindPairBinding (current) && current == pair;
                const auto result = inspectStudy (r, self, time, same);
                if (result.isNotEmpty()) message = result;
            }
        }
        if (self.idle && self.version.empty())
        {
            const auto host = host_identity::currentForMeasure (format.wrapper == 3);
            self.os = host.osBuild.toStdString();
            self.arch = host.processArchitecture.toStdString();
            self.executable = host.name.toStdString();
            self.version = host.exactVersion.toStdString();
        }
        return;
    }
    auto& run = *self.assigned;
    const auto side = self.side.load();
    if (! run.finished)
    {
        if (side <= post && ! lifetime && ! attach (callback, run)) run.abort();
        if (isPost) monitor (processor, run, time);
        if (run.ready && lifetime)
        {
            callback.serviceOwner();
            if (lifetime->detached.load()) run.abort();
            if (isPost && lifetime->reclaimed.load() && ! callback.ownsPostOutput())
            {
                // Keep all four observers published until the final B and
                // closing PRE have committed. Never wait on the audio thread.
                // monitor() still enforces cancellation and the 23 s deadline.
                if (run.relative.ticket && started && ! run.failed.load()
                    && ! run.relative.sealed.load()) return;
                run.capture.store (false);
                if (! drain (run)) run.abort();
                finish();
                run.finished = true;
            }
        }
    }
    if (run.finished)
    {
        if (lifetime)
        {
            if (run.ready)
            {
                lifetime->reclaimed.store (true);
                callback.retireAfterReclaim();
            }
            else callback.discardUnpublished();
        }
        self.publish = nullptr;
        self.current.retire();
        lifetime.reset();
        self.assigned.reset();
    }
}
}
