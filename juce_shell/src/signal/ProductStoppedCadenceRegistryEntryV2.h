// Included by ProductRegistry.cpp. No read/write from processBlock or V1 dispatch.
extern "C" HYPHA_SIGNAL_EXPORT hypha::signal_product::CadenceWordV2 kirin_hypha_product_stopped_observe_v2(
    unsigned op, hypha::signal_product::CadenceWordV2 token, const hypha::signal_product::CadenceDiscoveryV2* in,
    hypha::signal_product::CadenceDiscoveryV2* out, hypha::signal_product::CadenceWordV2 now, std::size_t size) noexcept
{
    using namespace hypha::signal_product;
    if (size!=sizeof(CadenceDiscoveryV2)) return 0;
    try
    {
        auto& reg=registry();
        const std::unique_lock<std::mutex> hold(reg.mutex,std::try_to_lock);
        if (!hold.owns_lock()) return 0;
        auto& book=reg.stoppedCadence;
        if (op==cadenceForget) { book.forget(token); return 1; }
        if (!in) return 0;
        if (op==cadencePublish) return book.publish(token,*in,now);
        if (op==cadenceRead && out)
            if (const auto found=book.find(*in,now)) { *out=*found; return 1; }
        return 0;
    }
    catch (...) { return 0; }
}
