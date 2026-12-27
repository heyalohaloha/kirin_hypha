#define U07Q_PROVIDER 1
#include "Bridge.h"

namespace hypha::u07q
{
extern U07Q_API const Api api {
    kirin_u07q_create, kirin_u07q_prepare, kirin_u07q_poll, kirin_u07q_conclude, kirin_u07q_destroy, kirin_u07q_qualification_evidence,
    kirin_hypha_signal_post_rt_block,
    kirin_hypha_signal_post_rt_block_f64,
    kirin_hypha_signal_post_rt_invalidate,
    kirin_hypha_signal_post_rt_released,
    kirin_hypha_signal_pre_rt_block,
    kirin_hypha_signal_pre_rt_block_f64,
    kirin_hypha_signal_pre_rt_invalidate,
    kirin_hypha_signal_trial_post,
    kirin_hypha_signal_trial_pre,
    kirin_hypha_signal_trial_ready,
    kirin_hypha_signal_trial_reclaimed,
    kirin_hypha_signal_trial_release_tail,
    kirin_hypha_signal_trial_service,
    kirin_hypha_signal_trial_start,
    kirin_hypha_signal_trial_stop,
    kirin_hypha_signal_post_rt_release_only,
    kirin_hypha_signal_post_rt_end,
    kirin_hypha_signal_trial_may_release,
};

Registry& registry()
{
    static Registry instance;
    return instance;
}

std::shared_ptr<Run> makeRun (Session* session, const receipts::Binding& binding, std::uint32_t process)
{
    auto run = std::make_shared<Run>();
    run->binding = binding;
    run->exchange = std::make_shared<receipts::Exchange> (process, binding);
    if (! run->exchange->claim (receipts::Producer::pre, 1, process, binding)
        || ! run->exchange->claim (receipts::Producer::post, 2, process, binding)) return {};
    run->owner.reset (api.prepare (session, binding.run), kirin_hypha_signal_trial_destroy);
    return run->owner ? run : nullptr;
}
}
