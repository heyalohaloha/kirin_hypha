#include "ProductAdmissionDiag.h"
#include "ProductEndpoint.h"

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
        return dir.getChildFile ("enable-auto-admission").existsAsFile()
            ? dir.getChildFile ("auto-admission.tsv") : juce::File {};
    }();
    return path;
}

void appendAdmissionDiagnostic (const juce::File& log, const char* why,
    const hypha::signal_product::EndpointIdentity* pre,
    const hypha::signal_product::EndpointIdentity* post,
    const hypha::signal_product::Status& state, bool statusKnown,
    const hypha::signal_product::RunSpec& request)
{
    using namespace hypha::signal_product;
    const auto side = [] (const EndpointIdentity* id) -> juce::String {
        if (! id || ! id->process) return "-";
        const auto exe = juce::String::fromUTF8 (id->host.executable).toLowerCase();
        const auto host = exe.startsWith ("logic pro") ? "Logic Pro" : exe.startsWith ("reaper") ? "REAPER"
            : exe.startsWith ("cubase") ? "Cubase" : exe.startsWith ("pro tools") ? "Pro Tools" : "Other";
        const auto ver = juce::String::fromUTF8 (id->host.version).retainCharacters ("0123456789. ()").substring (0, 48);
        juce::String result;
        return result << static_cast<juce::int64> (id->process) << ";" << host << ";" << ver << ";"
            << int (id->host.wrapper) << "/" << juce::String (static_cast<juce::int64> (id->host.rate)) << "/" << juce::String (static_cast<juce::int64> (id->host.buffer)) << "/"
            << juce::String (static_cast<juce::int64> (id->host.frames)) << "/" << int (id->host.channels) << "/" << int (id->host.precision)
            << ";" << int (id->route) << "/" << juce::String (static_cast<juce::int64> (id->topology));
    };
    // One line; a missing side/status is explicitly unknown, never 0-as-fact.
    juce::String row;
    row << juce::Time::getCurrentTime().toISO8601 (true) << "\t" << why
        << "\tpre=" << side (pre) << "\tpost=" << side (post)
        << "\tpair/plan=" << juce::String (static_cast<juce::int64> (request.pair)) << "/"
        << juce::String (static_cast<juce::int64> (request.plan)) << "\tavailable/generation/ready=";
    if (statusKnown)
        row << int (state.available) << "/" << juce::String (static_cast<juce::int64> (state.generation))
            << "/" << int (state.ready);
    else row << "-/-/-";
    if (log.getSize() < 262144) log.appendText (row + "\n");
}

}
Observation::Observation (bool messageThread)
    : log (messageThread ? &admissionLog() : nullptr)
{
    if (messageThread) scope.emplace(); // in-memory reason also feeds the product surface
}

void Observation::auHost (Word report, bool isPost, std::uint32_t pid, Word& seen)
{
    if (! enabled() || seen == report) return;
    seen = report;
    juce::String row;
    row << juce::Time::getCurrentTime().toISO8601 (true)
        << "\tAU_HOST_PROPERTY\t" << (isPost ? "POST" : "PRE") << "\tpid=" << static_cast<juce::int64> (pid)
        << "\tkind=" << static_cast<int> ((report >> 32) & 3u) << "\tversion32="
        << static_cast<juce::int64> (static_cast<std::uint32_t> (report)) << "\tchanged=" << static_cast<int> (report >> 63);
    if (log->getSize() < 262144) log->appendText (row + "\n");
}

void Observation::pre (ProductEndpoint& endpoint, const EndpointIdentity& e, const RunSpec& request)
{
    if (! enabled()) return; // the existing marker still gates file output
    const auto why = scope->first;
    const bool failedLookup = why && juce::String (why) != "PRE_NOT_ASSIGNED";
    if (endpoint.firstAdmissionDiagnostic ({ e.host.prepare, e.host.clockEpoch, 0, 0, 0, 0 }, failedLookup))
        appendAdmissionDiagnostic (*log, why, &e, nullptr, {}, false, request);
}

void Observation::post (ProductEndpoint& endpoint, const EndpointIdentity& e, const RunSpec& request,
                        const Status& state, bool statusKnown, bool valid, bool present,
                        const char* reason, Word mode, Word revision, bool noOutput)
{
    if (! enabled()) return; // the existing marker still gates file output
    const bool rejected = (mode == 0 || mode == 2) && e.route != 2 && noOutput && (! valid || ! present);
    if (endpoint.firstAdmissionDiagnostic (
            { e.host.prepare, e.host.clockEpoch, request.pair, request.plan, revision, mode }, rejected))
        appendAdmissionDiagnostic (*log, ! valid ? reason : scope->first ? scope->first : "STATUS_UNAVAILABLE",
                                   scope->peer(), &e, state, statusKnown, request);
}
}
