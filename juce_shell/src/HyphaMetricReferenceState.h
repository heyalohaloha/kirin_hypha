#pragma once
#include "HyphaMetricNeedle.h"
#include "HyphaReferenceSourcePreparation.h"
#include "reference_audition/ReferenceAuditionController.h"

// A Reference role whose baseline has no measurement yet: still being prepared, or known not to be usable.
// It reads the same facts as the REFERENCE page's stages (HyphaReferenceRuntimeView.h), so the instrument
// never says PREPARING while that page says the source cannot be used.
namespace hypha::metric_needle
{
struct Unmeasured
{
    Status status = Status::measuring;
    std::string reason = "preparing";
};

// Why a rejected or failed source cannot be measured, in the fixed public words (reasonText); empty while
// Reference retries it by itself.
inline std::string unusableSourceReason (const juce::String& code)
{
    if (code == "reference_source_cache_full" || code == "reference_source_copy_failed" || code == "reference_source_revalidating")
        return {};
    if (code == "source_changed" || code == "reference_source_changed" || code == "reference_source_audio_mismatch")
        return "source_changed";
    if (code == "channel_layout_unsupported") return "unsupported_format";
    if (code == "source_open_failed" || code == "source_decode_failed" || code == "reference_source_open_failed"
        || code == "reference_source_decode_failed" || code == "reference_source_read_failed"
        || code == reference_audition::sourceReadBlocked)
        return "read_failed";
    return "source_unavailable";
}

inline Unmeasured unmeasured (const reference_audition::Snapshot& runtime, const reference_audition::Snapshot& role)
{
    using Runtime = reference_audition::RuntimeState;
    using Pages = reference_audition::AuditionPageState;
    const auto known = [] (std::string reason) {
        return reason.empty() ? Unmeasured {} : Unmeasured { Status::unavailable, std::move (reason) };
    };
    const auto& code = role.rejectionCode;
    switch (role.state)
    {
        case Runtime::rejected: return known (unusableSourceReason (code));
        case Runtime::ready:
            if (role.auditionPages == Pages::readFailed) return known ("read_failed");
            if (role.auditionPages == Pages::sourceUnavailable && role.sourceFailureReason.isNotEmpty())
                return known (unusableSourceReason (role.sourceFailureReason));
            break;
        case Runtime::waiting:
            if (code == "reference_selection_unavailable" || code == "reference_version_unselected"
                || code == "reference_checks_empty" || code == "reference_candidates_empty")
                return known ("select_reference_post");
            if (code == "reference_cues_empty") return known ("source_unavailable");
            if (code == "reference_source_read_failed") return known ("read_failed");
            if (code == "reference_source_unavailable")
            {
                using reference_ui::SourcePreparation;
                switch (reference_ui::unavailableSourcePreparation (runtime, role))
                {
                    case SourcePreparation::pending: return {};
                    case SourcePreparation::analysisFailed: return known ("analysis_failed");
                    case SourcePreparation::unavailable:
                    {
                        auto reason = unusableSourceReason (role.sourceFailureReason);
                        return known (reason.empty() ? "source_unavailable" : std::move (reason));
                    }
                }
                break;
            }
            break;
        case Runtime::verifying: case Runtime::disconnected: break;
    }
    return {};
}
}
