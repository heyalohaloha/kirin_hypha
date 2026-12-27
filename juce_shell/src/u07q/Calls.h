#pragma once
#include "Bridge.h"
// Redirect the native adapter only in the non-distributable modules.
#define kirin_hypha_signal_post_rt_block ::hypha::u07q::api.post_rt_block
#define kirin_hypha_signal_post_rt_block_f64 ::hypha::u07q::api.post_rt_block_f64
#define kirin_hypha_signal_post_rt_invalidate ::hypha::u07q::api.post_rt_invalidate
#define kirin_hypha_signal_post_rt_released ::hypha::u07q::api.post_rt_released
#define kirin_hypha_signal_pre_rt_block ::hypha::u07q::api.pre_rt_block
#define kirin_hypha_signal_pre_rt_block_f64 ::hypha::u07q::api.pre_rt_block_f64
#define kirin_hypha_signal_pre_rt_invalidate ::hypha::u07q::api.pre_rt_invalidate
#define kirin_hypha_signal_trial_post ::hypha::u07q::api.trial_post
#define kirin_hypha_signal_trial_pre ::hypha::u07q::api.trial_pre
#define kirin_hypha_signal_trial_ready ::hypha::u07q::api.trial_ready
#define kirin_hypha_signal_trial_reclaimed ::hypha::u07q::api.trial_reclaimed
#define kirin_hypha_signal_trial_release_tail ::hypha::u07q::api.trial_release_tail
#define kirin_hypha_signal_trial_service ::hypha::u07q::api.trial_service
#define kirin_hypha_signal_trial_start ::hypha::u07q::api.trial_start
#define kirin_hypha_signal_trial_stop ::hypha::u07q::api.trial_stop

#define kirin_hypha_signal_post_rt_release_only ::hypha::u07q::api.post_rt_release_only
#define kirin_hypha_signal_post_rt_end ::hypha::u07q::api.post_rt_end
#define kirin_hypha_signal_trial_may_release ::hypha::u07q::api.trial_may_release
