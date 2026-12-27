//! Test-only newest exact PRE/POST differences.
use super::*;

pub(in crate::spectrum_exchange) fn newest_exact_difference(
    post: &SpectrumHistory,
    pre: &SpectrumHistory,
) -> Option<SpectrumDifference> {
    post.frames().rev().find_map(|post_frame| {
        pre.matching_presentation_end(post_frame.presentation_end_samples)
            .and_then(|pre_frame| difference_post_minus_pre(post_frame, pre_frame))
    })
}

pub(in crate::spectrum_exchange) fn newest_exact_perceptual_difference(
    post: &PerceptualHistory,
    pre: &PerceptualHistory,
) -> Option<PerceptualDifference> {
    post.frames().rev().find_map(|post_frame| {
        pre.matching_presentation_end(post_frame.presentation_end_samples)
            .and_then(|pre_frame| perceptual_difference_post_minus_pre(post_frame, pre_frame))
    })
}
