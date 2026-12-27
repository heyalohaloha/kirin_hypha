#include "../HyphaEvidenceTimestamp.h"
#include "../HyphaJsonText.h"
#include "../PluginProcessor.h"
#include "HyphaBuildIdentity.h"
#include "../AtomicFile.h"
#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <unistd.h>
#endif

namespace hypha::u07q
{
namespace
{
Word now() { return live_compare::callbackWallNanos(); }
juce::File root()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Kirin Hypha U07Q");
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
    return storage::writeText (file, hypha::json_text::toString (value), false, false, "\n");
}
}
Controller::~Controller()
{
    if (! registered) return;
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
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
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
    if (! registered || self.assigned || reserved() || pending.valid()) return "U07Q | Busy";
    if (! processor.isPostRole())
    {
        self.side.store (choice == 701 ? tapA : choice == 702 ? tapB : pre);
        self.positive.store (0);
        return message = choice == 701 ? "U07Q | Passive A" : choice == 702 ? "U07Q | Passive B" : "U07Q | PRE";
    }
    const auto time = now();
    if (revision.load() != seen || self.version.empty()) return "U07Q | No current host identity";
    Format shapes[count] {};
    Word render[count] {};
    if (! self.passive.read (shapes[post], time, render[post])) return "U07Q | No fresh callback";
    if (! root().createDirectory().wasOk()) return "U07Q | Documents unavailable";
    if (choice == 703)
    {
        session.reset();
        stage = 0;
        auto data = row (self, shapes[post], 0);
        confirmation = juce::Uuid().toString();
        data.getDynamicObject()->setProperty ("confirmation", confirmation);
        data.getDynamicObject()->setProperty ("tone", false);
        data.getDynamicObject()->setProperty ("peak_dbfs", -20);
        return writeJson (root().getChildFile ("observed.json"), data)
            ? "U07Q | observed.json saved" : "U07Q | Write failed";
    }
    if (choice != 704 || stage >= 7 || processor.outputStates() != 0)
        return "U07Q | Check pair or output";
    const bool bitwig = self.executable.rfind ("BitwigPluginHost-", 0) == 0
        || self.executable.rfind ("BitwigAudioEngine-", 0) == 0;
    auto missingRole = [&] (const char* role) -> juce::String
    {
        // A missing local role does not prove that the peer is in another process.
        // Record the missing observation, not a fabricated process or approval.
        auto blocked = row (self, shapes[post], 0);
        auto* facts = blocked.getDynamicObject();
        facts->setProperty ("status", "not_started");
        facts->setProperty ("blocking_reason", "role_not_visible_in_this_process");
        facts->setProperty ("missing_role", role);
        const bool saved = writeJson (root().getChildFile ("rejected.json"), blocked);
        return juce::String ("U07Q | Check Bitwig plug-in hosting: Together or Within Bitwig")
            + (saved ? "" : " | Reason could not be saved");
    };
    if (! processor.localBlindPairBinding (pair))
        return bitwig ? missingRole ("selected PRE") : "U07Q | Check pair or output";
    Participant* roles[count] { nullptr, &self, nullptr, nullptr };
    for (auto* p : r.participants)
    {
        const auto side = p->side.load();
        if (side == post || (side == pre && p->id != pair.preInstanceId)) continue;
        if (roles[side]) return "U07Q | Duplicate instance";
        roles[side] = p;
    }
    const auto file = root().getChildFile ("pin.json");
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
    PassiveObservation observations[count] {};
    CadenceWindow cadences[count] {};
    Word roleChecked[count] {};
    for (unsigned i = 0; i < count; ++i)
    {
        auto* p = roles[i];
        const juce::String prefix = juce::String ("U07Q | ") + names[i] + ": ";
        if (! p) return bitwig ? missingRole (names[i]) : prefix + "role not visible to this process";
        if (p->assigned || p->current.hasStorage() || p->id.empty()) return prefix + "role unavailable";
        PassiveIssue issue {};
        auto& cadence = cadences[i];
        const auto readAt = now();
        if (! p->passive.read (shapes[i], readAt, render[i], &issue, &cadence, &observations[i]))
            return prefix + passiveIssueText (issue);
        if (! p->idle) return prefix + "role not idle";
        if (render[i] == UINT64_MAX) return prefix + "valid native clock not supplied";
       #if JUCE_WINDOWS
        if (shapes[i].wrapper == 2)
        {
            const auto verdict = cadence.compare (static_cast<std::uint32_t> (buffer), shapes[i].frames, shapes[i].rate);
            if (verdict == CadenceWindow::Verdict::wrongBuffer)
                return prefix + "DAW buffer setting does not match the observed stopped block size";
            if (verdict == CadenceWindow::Verdict::notPaced)
                return prefix + "stopped callback timing does not corroborate that buffer setting";
            if (verdict == CadenceWindow::Verdict::waiting)
                return prefix + "waiting for fresh stopped callbacks with native timing";
        }
       #endif
        if (! shapes[post].same (shapes[i]) || p->os != self.os || p->version != self.version
            || p->executable != self.executable || p->arch != self.arch)
            return prefix + "callback format or exact host differs";
        for (unsigned k = 0; k < i; ++k)
            if (roles[k]->id == p->id) return "U07Q | Repeated identity";
        const auto positive = p->positive.load();
        const auto checkedAt = now();
        roleChecked[i] = checkedAt;
        if (i >= tapA && (! positive || positive > checkedAt || checkedAt - positive > 600000000000ULL))
            return "U07Q | Check A/B positive controls";
        const juce::String name (names[i]);
        data->setProperty (name, row (*p, shapes[i], buffer));
       #if JUCE_WINDOWS
        if (shapes[i].wrapper == 2)
            data->setProperty (name + "_cadence_source", cadence.prefetch ? "native_prefetch_time" : "realtime_interval");
       #endif
        if (i >= tapA) data->setProperty (name + "_positive_ns", juce::int64 (positive));
        data->setProperty (name + "_id", juce::String (p->id));
        data->setProperty (name + "_prepare", juce::String (juce::uint64 (shapes[i].epoch)));
    }
    const auto text = hypha::json_text::toString (request, true).toStdString();
    if (! session)
    {
        plan = ++r.serial;
        fixed = text;
        session.reset (api.create (reinterpret_cast<const std::uint8_t*> (text.data()), text.size(),
                                   plan, plan, pair.generation, shapes[pre].epoch, shapes[post].epoch));
        stage = 0;
    }
    if (! session || fixed != text) { session.reset(); return "U07Q | Pin mismatch or new setup"; }
    // Only the stable pin participates in the seven-take session identity.
    // Per-take observational facts are appended after the existing comparison.
    data->setProperty ("qualification_trace_version", 2);
    auto* facts = new juce::DynamicObject();
    for (unsigned i = 0; i < count; ++i)
    {
        const auto& ob = observations[i];
        const auto& cadence = cadences[i];
        auto* item = new juce::DynamicObject();
        item->setProperty ("checked_ns", juce::int64 (roleChecked[i]));
        item->setProperty ("callback_ns", juce::int64 (ob.callbackNs));
        item->setProperty ("native_render", ob.render != UINT64_MAX ? juce::var (juce::int64 (ob.render)) : juce::var());
        item->setProperty ("native", ob.render != UINT64_MAX);
        item->setProperty ("stopped", cadence.callbacks > 0);
        item->setProperty ("position_reported", cadence.callbacks > 0);
        item->setProperty ("idle", roles[i]->idle);
        item->setProperty ("cadence_elapsed_ns", juce::int64 (cadence.elapsedNs));
        item->setProperty ("cadence_samples", juce::int64 (cadence.samples));
        item->setProperty ("cadence_callbacks", juce::int64 (cadence.callbacks));
        item->setProperty ("cadence_prefetch", cadence.prefetch);
        facts->setProperty (names[i], juce::var (item));
    }
    data->setProperty ("passive_observations", juce::var (facts));
    const auto id = ++r.serial;
   #if JUCE_WINDOWS
    const auto process = static_cast<std::uint32_t> (::_getpid());
   #else
    const auto process = static_cast<std::uint32_t> (::getpid());
   #endif
    directory = root().getChildFile (juce::Uuid().toString());
    data->setProperty ("prepared_utc", hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()));
    data->setProperty ("trial", directory.getFileName());
    data->setProperty ("stage", int (stage + 1));
    data->setProperty ("process", juce::int64 (process));
    data->setProperty ("plan", juce::int64 (plan));
    data->setProperty ("run", juce::int64 (id));
    data->setProperty ("status", "prepared");
    if (! directory.createDirectory().wasOk()
        || ! writeJson (directory.getChildFile ("evidence.json"), request)) return "U07Q | Write failed";
    // One continuously prepared native timeline for all seven runs. Only
    // the take ID changes. Reprepare discards the whole clock epoch.
    auto run = makeRun (session.get(), { plan, plan, pair.generation, id, plan, plan }, process);
    if (! run) { session.reset(); return "U07Q | Unsupported trial"; }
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
    cursors[0] = {}; cursors[1] = {};
    trace.clear();
    measured = nullptr; samples = 0; measureStart = 0;
    issued = time;
    openedAt = 0;
    savedInterruption = started = false;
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

const char* Controller::startBlock() const noexcept
{
    const auto* run = self.assigned.get();
    const auto tick = now();
    if (! run || started || run->failed.load()) return "U07Q: No current start offer";
    if (! run->ready) return "U07Q: Waiting for PRE and POST";
    if (! run->clock.closed.load()) return "U07Q: Waiting for a matching stopped clock";
    if (! run->a.witnessed (tick, run->expected[post].rate)) return "U07Q: Waiting for quiet at A";
    if (! run->b.witnessed (tick, run->expected[post].rate)) return "U07Q: Waiting for quiet at B";
    return nullptr;
}

bool Controller::ready() const noexcept
{
    return startBlock() == nullptr;
}

bool Controller::start (KirinHyphaProcessorBase& processor, signal_measure::NativeCallback& callback, Word seq)
{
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
    if (time - issued > 170000000000ULL || (started && time - openedAt > 23000000000ULL)) run.abort (4);
    if (! drain (run)) run.abort (5);
    if (! run.ready)
    {
        Participant* roles[count] {};
        for (auto* p : registry().participants)
            if (p->assigned.get() == &run) roles[p->side.load()] = p;
        if (time - issued > 2000000000 || run.failed.load())
        {
            run.abort();
            run.finished = true;
            session.reset();
            message = "U07Q | Publication failed";
            return;
        }
        if (! roles[pre] || ! roles[pre]->publish || ! self.publish || ! roles[tapA] || ! roles[tapB]) return;
        run.ready = true;
        self.publish->store (true);
        roles[pre]->publish->store (true);
    }
    if (started && run.failed.load() && ! savedInterruption)
    {
        snapshotInterruption (run);
        savedInterruption = true;
    }
    const auto capture = api.poll (session.get(), &measured, &samples, &measureStart);
    if (capture == 0) { measured = nullptr; samples = 0; }
    if (capture == 0 || lifetime->detached.load()) run.abort (6);
    if (started && capture == 1 && time - openedAt > 500000000 && ! run.lastWrite.load())
        run.abort (7);
    if (run.failed.load())
    {
        api.trial_stop (run.owner.get());
        message = "U07Q | Interrupted. Release after quiet";
    }
    else if (capture == 2) message = "U07Q | Captured. Release after quiet";
    else if (started) message = run.lastWrite.load() ? "U07Q | TEST SIGNAL / tail" : "U07Q | Waiting for mute";
}

void Controller::service (KirinHyphaProcessorBase& processor, signal_measure::NativeCallback& callback)
{
    auto& r = registry();
    std::lock_guard<std::mutex> guard (r.lock);
    const bool isPost = processor.isPostRole();
    if (! registered)
    {
        self.side.store (isPost ? post : pre);
        r.participants.push_back (&self);
        registered = true;
    }
    self.current.collect();
    collectReport();
    const auto time = now();
    const auto generation = revision.load();
    if (generation != seen)
    {
        seen = generation;
        if (self.assigned) self.assigned->abort();
        else { session.reset(); stage = 0; }
        self.version.clear();
        confirmation.clear();
    }
    if (! self.assigned)
    {
        self.id = processor.instanceId().toStdString();
        Format format;
        Word render = 0;
        self.idle = self.passive.read (format, time, render) && processor.outputStates() == 0;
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
