#include "../HyphaEvidenceTimestamp.h"
#include "ProToolsAdmissionLabel.h"
#include "SonarDiagnosticLabel.h"
#include "ProductAdmissionDiag.h"
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
 #include "ProductStoppedEvidence.h"
#endif
#include "AdmissionObservationStages.h"
#include "ProductEndpoint.h"
#include "ProductBlockMessage.h"
#include "ProductWaitCause.h"
#include "ProductPeerDiag.h"
#include "LeakWitness.h"
#include <map>
#include "OwnPluginClocks.h"

namespace hypha::signal_product::admission_diag
{
namespace
{
// An explicit marker in per-user Application Data enables only this local
// diagnostic. No project IDs, file paths, content or account data are written.
const juce::File& admissionLog()
{
    static const auto path = [] {
        const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Kirin Hypha").getChildFile ("Diagnostics");
        // Cache the path, not whether someone enabled diagnostics before the host first opened.
        // Each write is still checked against the opt-in marker and size limit below.
        return dir.getChildFile ("auto-admission.tsv");
    }();
    return path;
}

bool mayAppendAdmissionRow (const juce::File& file)
{
    return file != juce::File {} && file.getSiblingFile ("enable-auto-admission").existsAsFile();
}
bool appendBounded (const juce::File& log, const juce::String& row)
{
    if (! mayAppendAdmissionRow (log)) return false;
    static juce::InterProcessLock policy ("KirinHyphaAutoAdmissionDiagnostic");
    if (! policy.enter (0)) return false; // existing message thread, no wait
    const juce::ScopeGuard leave { [] { policy.exit(); } };
    if (! mayAppendAdmissionRow (log)) return false;
    const auto bytes = row.getNumBytesAsUTF8() + 1u;
    if (! appendFitsDiagnosticSegment (0, bytes)) return false;
    if (! appendFitsDiagnosticSegment (static_cast<std::size_t> (log.getSize()), bytes))
    {
        const auto old = log.getSiblingFile ("auto-admission.previous.tsv");
        // Keep the most recent complete segment; never rewrite a shared active row.
        if (old.exists() && ! old.deleteFile()) return false;
        if (! log.moveFileTo (old)) return false;
    }
    return log.appendText (row + "\n", false, false, "\n");
}

// 戻り値が true の時だけ、呼んだ側が中身の行を書く。message thread のみ。
bool noteRepeat (const juce::File& log, AdmissionDiagnosticRepeat& run, const char* tag, const juce::String& content)
{
    const auto outcome = run.observe (content.toStdString(), juce::Time::getMillisecondCounter());
    if (outcome.repeated != 0)
    {
        juce::String row;
        row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\t" << tag
            << "\tREPEATED\tcount=" << static_cast<juce::uint64> (outcome.repeated);
        appendBounded (log, row);
    }
    return outcome.write;
}
AdmissionDiagnosticRepeat& repeatFor (const void* owner, int kind)
{
    static std::map<std::pair<const void*, int>, AdmissionDiagnosticRepeat> runs;
    if (runs.size() > 64u) runs.clear(); // 古い instance の分は捨てる（もう一度 1 行書くだけ）
    return runs[{ owner, kind }];
}
using namespace hypha::signal_product::peer_diag;
juce::String peerRow (const hypha::signal_product::peer_diag::Note& n)
{
    juce::String text;
    if (! n.reregister)
    {
        static constexpr const char* paths[] { "-", "detach", "admit", "late_full", "late_alloc" };
        text << "SIGNAL_PEERS\tpath=" << paths[static_cast<unsigned> (n.path) % 5u];
        if (n.path == Path::detach || n.path == Path::admit)
            text << "\trole=" << (n.post ? "post" : "pre") << "\troute=" << int (n.route)
                 << "\tsame_project=" << (n.sameProject ? 1 : 0);
        return text;
    }
    static constexpr std::pair<std::uint32_t, const char*> names[] {
        { invalidation, "invalidation" }, { released, "native_release" }, { emptyIdentity, "ineligible:empty" },
        { unobserved, "ineligible:unobserved" }, { frames, "frames" }, { epoch, "epoch" }, { prepare, "prepare" },
        { buffer, "buffer" }, { device, "device" }, { format, "format" }, { route, "route" },
        { topology, "topology" }, { identity, "identity" }, { request, "request" }, { transfer, "transfer" } };
    juce::StringArray why;
    for (const auto& [bit, name] : names)
        if (n.why & bit)
            why.add (bit == frames ? "frames:" + juce::String (n.framesWas) + ">" + juce::String (n.framesNow)
                                   : juce::String (name));
    text << "SIGNAL_REREGISTER\trole=" << (n.post ? "post" : "pre") << "\tpaired=" << (n.paired ? 1 : 0)
         << "\twhy=" << (why.isEmpty() ? juce::String ("unknown") : why.joinIntoString (","))
         << "\tkept=" << (n.kept ? 1 : 0);
    return text;
}

bool appendAdmissionDiagnostic (const juce::File& log, const char* why,
    const hypha::signal_product::EndpointIdentity* pre,
    const hypha::signal_product::EndpointIdentity* post,
    const hypha::signal_product::Status& state, bool statusKnown,
    const hypha::signal_product::RunSpec& request, bool localStoppedVst3Geometry = false, const char* localMacFamily = nullptr, bool localMacHal = false, const char* stoppedContentPlan = nullptr,
    AdmissionDiagnosticRepeat* repeat = nullptr)
{
    using namespace hypha::signal_product;
    const auto side = [] (const EndpointIdentity* id) -> juce::String {
        if (! id || ! id->process) return "-";
        const auto exe = juce::String::fromUTF8 (id->host.executable).toLowerCase();
        const auto host = exe.startsWith ("logic pro") ? "Logic Pro" : exe.startsWith ("reaper") ? "REAPER"
            : studioDeviceBufferNotice (id->host.wrapper, id->host.executable) ? "Studio Pro"
            : cubaseVst3DeviceBufferNotice (id->host.wrapper, id->host.executable) ? "Cubase" : proToolsAaxDiagnostic (id->host.wrapper, exe.toRawUTF8()) ? "Pro Tools"
            : sonarDiagnosticLabel (id->host.wrapper, exe.toRawUTF8());
        const auto ver = juce::String::fromUTF8 (id->host.version).retainCharacters ("0123456789. ()").substring (0, 48);
        juce::String result;
        return result << static_cast<juce::int64> (id->process) << ";" << host << ";" << ver << ";"
            << int (id->host.wrapper) << "/" << juce::String (static_cast<juce::int64> (id->host.rate)) << "/" << juce::String (static_cast<juce::int64> (id->host.buffer)) << "/"
            << juce::String (static_cast<juce::int64> (id->host.frames)) << "/" << int (id->host.channels) << "/" << int (id->host.precision)
            << ";" << int (id->route) << "/" << juce::String (static_cast<juce::int64> (id->topology));
    };
    // One line; a missing side/status is explicitly unknown, never 0-as-fact.
    juce::String row;
    row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\t" << why
        << "\tpre=" << side (pre) << "\tpost=" << side (post)
        << "\tpre_clock_offer=" << stoppedDiagnosticClock (pre && pre->process ? pre->host.clockSource : 0)
        << "\tpost_clock_offer=" << stoppedDiagnosticClock (post && post->process ? post->host.clockSource : 0)
        << "\tpair/plan=" << juce::String (static_cast<juce::int64> (request.pair)) << "/"
        << juce::String (static_cast<juce::int64> (request.plan)) << "\tavailable/generation/ready=";
    if (statusKnown)
        row << int (state.available) << "/" << juce::String (static_cast<juce::int64> (state.generation))
            << "/" << int (state.ready);
    else row << "-/-/-";
    // Host classification can be known before live endpoint identity exists.
    // Leave pre/post unobserved rather than inventing a PID or callback shape.
    if (why && sonarStoppedObservationStage (why) != 0) row << "\thost_family=Sonar/Cakewalk";
    else if (why && cubaseBeforeEndpointIdentity (why)) row << "\thost_family=Cubase";
    if (auto* receipt = selectedPreReceipt (why ? why : "", pre && pre->process, post != nullptr))
        row << "\tselected_pre=" << receipt;
    if (localStoppedVst3Geometry) row << "\tlocal_vst3_geometry=observed";
    if (localMacFamily) row << "\tlocal_hal_family=" << localMacFamily
                            << "\tlocal_hal=" << (localMacHal ? "observed" : "not_confirmed");
    if (stoppedContentPlan) row << "\tcontent_plan_v2=" << stoppedContentPlan;
    if (repeat != nullptr && ! noteRepeat (log, *repeat, why, row.fromFirstOccurrenceOf ("\t", false, false))) return true;
    if (repeat == nullptr) return appendBounded (log, row);
    const auto written = appendBounded (log, row);
    if (! written) repeat->forget();
    return written;
}

}
void appendLogicStartRequest (bool automatic, Word generation, std::uint32_t pid, LogicAttempt step)
{
    const auto& log = admissionLog();
    if (! mayAppendAdmissionRow (log)) return;
    // This message-thread sequence belongs to a PID/logging lifetime, not to a
    // physical click, runtime sample, result, or serialized request/run ID.
    static Word recorded = 0;
    if (recorded == UINT64_MAX) return;
    const auto accepted = step == LogicAttempt::nativeAccepted;
    juce::String row;
    row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\t"
        << (accepted ? "LOGIC_REQUEST_ACCEPTED" : "LOGIC_REQUEST_REJECTED")
        << "\tmode=" << (automatic ? "AUTO" : "SIGNAL") << "\tpid=" << static_cast<juce::int64> (pid)
        << "\tcontrol_generation=" << juce::String (static_cast<juce::uint64> (generation))
        << "\tattempt=" << juce::String (static_cast<juce::uint64> (++recorded))
        << "\tstage=" << logicAttemptLabel (step);
    appendBounded (log, row);
}

void appendWaitCauses()
{
#if defined (KIRIN_HYPHA_STOPPED_EVIDENCE)
    stopped_evidence::flush(); // existing non-RT service, outside registry mutex
#endif
    if (const auto note = witnessLatch.take())
        if (const auto& log = admissionLog(); mayAppendAdmissionRow (log))
        {
            const auto& d = note->first;
            static constexpr std::pair<Word, const char*> names[] {
                { witness_why::heard, "heard" }, { witness_why::gap, "gap" }, { witness_why::render, "render" },
                { witness_why::position, "position" }, { witness_why::transport, "transport" },
                { witness_why::recording, "recording" }, { witness_why::busy, "busy" },
                { witness_why::offline, "offline" }, { witness_why::bypass, "bypass" },
                { witness_why::input, "input" }, { witness_why::facts, "facts" },
                { witness_why::prepare, "prepare" }, { witness_why::shape, "shape" },
                { witness_why::interval, "interval" }, { witness_why::collision, "collision" },
                { witness_why::stale, "stale" }, { witness_why::future, "future" },
                { witness_why::torn, "torn" }, { witness_why::gone, "gone" } };
            juce::StringArray why;
            for (const auto& [bit, name] : names)
                if (d.bits & bit) why.add (name);
            juce::String row;
            row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime())
                << "\tSIGNAL_WITNESS\tpeer=" << (d.peer != nullptr ? d.peer : "-") << "\troute=" << int (d.route)
                << "\trole=" << (d.post ? "post" : "pre") << "\treason=" << (why.isEmpty() ? juce::String ("unknown") : why.joinIntoString ("+"))
                << "\tgap_ms=" << static_cast<juce::int64> (d.gapMs) << "\tstale_ms=" << static_cast<juce::int64> (d.staleMs)
                << "\trender_delta=" << static_cast<juce::int64> (d.renderDelta)
                << "\tposition_delta=" << static_cast<juce::int64> (d.positionDelta)
                << "\tintervals=" << static_cast<juce::int64> (d.intervals);
            appendBounded (log, row);
        }
    peer_diag::book.drain ([] (const peer_diag::Note& note) {
        if (const auto& log = admissionLog(); mayAppendAdmissionRow (log))
            appendBounded (log, hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime())
                                    + "\t" + peerRow (note));
    });
    // Once per process: the DAW was seen to count continuous time for every plug-in on its own.
    if (const auto& log = admissionLog(); ownPluginClocksNote.load() != 0 && mayAppendAdmissionRow (log))
        if (const auto apart = ownPluginClocksNote.exchange (0); apart != 0)
        {
            juce::String row;
            row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime())
                << "\tOWN_PLUGIN_CLOCKS\tapart_samples=" << static_cast<juce::int64> (apart);
            if (! appendBounded (log, row)) ownPluginClocksNote.store (apart);
        }
    const std::pair<const char*, wait_cause::Latch*> latches[] {
        { "registry", &wait_cause::registryLatch }, { "endpoint", &wait_cause::endpointLatch } };
    static juce::String last[2];
    static juce::uint32 at[2] {};
    for (int i = 0; i < 2; ++i)
    {
        const auto note = latches[i].second->take();
        if (note.cause == wait_cause::Cause::none) continue;
        const auto& log = admissionLog();
        if (! mayAppendAdmissionRow (log)) continue;
        // A lasting condition repeats every block; write it at most every 2 seconds.
        const juce::String cause (wait_cause::word (note.cause));
        const auto now = juce::Time::getMillisecondCounter();
        if (cause == last[i] && now - at[i] < 2000) continue;
        juce::String row;
        row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\tSIGNAL_WAIT\tside=" << latches[i].first
            << "\tcause=" << cause << "\tms=" << static_cast<juce::uint64> (note.ms);
        if (note.cause == wait_cause::Cause::renderClock)
            if (const auto edge = static_cast<wait_cause::WindowEdge> (wait_cause::windowEdge.exchange (0));
                edge != wait_cause::WindowEdge::none)
                row << "\tedge=" << wait_cause::windowEdgeWord (edge);
        if (appendBounded (log, row)) { last[i] = cause; at[i] = now; }
    }
}

Word beginLogicAutoPress (Word generation, std::uint32_t pid)
{
    const auto& log = admissionLog();
    if (! mayAppendAdmissionRow (log)) return 0;
    static Word next = 0; // the existing message thread is the sole writer
    if (next == UINT64_MAX) return 0;
    const auto press = ++next;
    return appendLogicAutoPress (press, generation, pid, "ui_press") ? press : 0;
}

bool appendLogicAutoPress (Word press, Word generation, std::uint32_t pid, const char* observation)
{
    if (! press) return false;
    const auto& log = admissionLog();
    if (! mayAppendAdmissionRow (log)) return false;
    juce::String row;
    row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\tLOGIC_AUTO_PRESS"
        << "\tpid=" << static_cast<juce::int64> (pid) << "\tpress=" << static_cast<juce::uint64> (press)
        << "\tcontrol_generation=" << static_cast<juce::uint64> (generation) << "\tobservation=" << observation;
    return appendBounded (log, row);
}

Observation::Observation (bool messageThread)
    : log (messageThread ? &admissionLog() : nullptr)
{
    if (messageThread) scope.emplace(); // in-memory reason also feeds the product surface
}

void Observation::auHost (Word report, bool isPost, std::uint32_t pid, Word& seen)
{
    if (! enabled() || seen == report) return;
    juce::String row;
    row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime())
        << "\tAU_HOST_PROPERTY\t" << (isPost ? "POST" : "PRE") << "\tpid=" << static_cast<juce::int64> (pid)
        << "\tkind=" << static_cast<int> ((report >> 32) & 3u) << "\tversion32="
        << static_cast<juce::int64> (static_cast<std::uint32_t> (report)) << "\tchanged=" << static_cast<int> (report >> 63);
    // A size-cap, transient write failure or denied marker is not a delivered observation.
    if (appendBounded (*log, row)) seen = report;
}

void Observation::pre (ProductEndpoint& endpoint, const EndpointIdentity& e, const RunSpec& request)
{
    if (! enabled()) return; // the existing marker still gates file output
    const auto why = scope->first;
    const bool failedLookup = why && juce::String (why) != "PRE_NOT_ASSIGNED";
    auto& transition = endpoint.admissionDiagnostic();
    const AdmissionDiagnosticTransition::Key key { e.host.prepare, request.pair, request.plan, 0 };
    if (failedLookup && transition.needed (key, why)
        && appendAdmissionDiagnostic (*log, why, &e, nullptr, {}, false, request))
        transition.delivered (key, why);
    else if (! failedLookup) transition.reset();
}

void Observation::post (ProductEndpoint& endpoint, const EndpointIdentity& e, const RunSpec& request,
                        const Status& state, bool statusKnown, bool valid, bool present,
                        const char* reason, Word mode, Word revision, bool noOutput)
{
    if (! enabled()) return; // the existing marker still gates file output
    if ((mode == 0 || mode == 2) && scope->clockRun && scope->clockTake
        && statusKnown && mayAppendAdmissionRow (*log))
    {
        auto& clock = endpoint.stoppedClockDiagnostic();
        const auto same = stoppedDiagnosticWorkerLabel (scope->workerObservation);
        // A new row each time the count of crossed blocks doubles, not on every one.
        unsigned doubled = 0;
        for (auto n = scope->crossedBlocks; n != 0; n >>= 1) ++doubled;
        const AdmissionDiagnosticTransition::Key clockKey { scope->clockRun, scope->clockTake,
                                                            scope->workerObservation | (Word (doubled) << 56), mode };
        if (clock.needed (clockKey, same))
        {
            juce::String row;
            row << hypha::evidence_timestamp::localIso8601 (juce::Time::getCurrentTime()) << "\tSTOPPED_CLOCK"
                << "\tmode=" << (mode == 0 ? "AUTO" : "SIGNAL")
                << "\trun=" << static_cast<juce::uint64> (scope->clockRun)
                << "\ttake=" << static_cast<juce::uint64> (scope->clockTake)
                << "\tpre_clock_source=" << stoppedDiagnosticClock (scope->preClock)
                << "\tpost_clock_source=" << stoppedDiagnosticClock (scope->postClock)
                << "\tworker_relation=" << same.data();
            if (scope->workerObservation) row << "\trelative_first_frame=" << static_cast<juce::uint64> (scope->workerObservation >> 2);
            if (scope->crossedBlocks) row << "\tcrossed_worker_blocks=" << static_cast<juce::uint64> (scope->crossedBlocks);
            // run・take・最初の frame は毎回変わるので、同じ中身かの判定には入れない。
            auto& repeat = repeatFor (&endpoint, 0);
            const auto content = juce::String (static_cast<juce::uint64> (mode)) + stoppedDiagnosticClock (scope->preClock)
                + stoppedDiagnosticClock (scope->postClock) + same.data();
            if (! noteRepeat (*log, repeat, "STOPPED_CLOCK", content)) clock.delivered (clockKey, same);
            else if (appendBounded (*log, row)) clock.delivered (clockKey, same);
            else repeat.forget();
        }
    }
    const bool rejected = (mode == 0 || mode == 2) && e.route != 2 && noOutput && (! valid || ! present);
    const auto* why = ! valid ? reason : scope->first ? scope->first : "STATUS_UNAVAILABLE";
    auto& transition = endpoint.admissionDiagnostic();
    // Revision and clockEpoch may advance on every passive poll while one
    // cause remains. They must not consume the bounded event log by themselves.
    juce::ignoreUnused (revision);
    const AdmissionDiagnosticTransition::Key key { e.host.prepare, request.pair, request.plan, mode };
    if (rejected && why && transition.needed (key, why)
        && appendAdmissionDiagnostic (*log, why, scope->peer(), &e, state, statusKnown, request, scope->localStoppedVst3Geometry, scope->localMacStoppedFamily, scope->localMacStoppedHal, scope->stoppedContentPlan,
            &repeatFor (&endpoint, 1)))
        transition.delivered (key, why);
    else if (! rejected) transition.reset();
}
}
