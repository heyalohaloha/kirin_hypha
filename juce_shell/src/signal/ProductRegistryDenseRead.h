std::unique_ptr<DenseSweepModel> takeDenseSweepModel(std::uint64_t serial,std::uint64_t run,
    std::uint64_t generation,std::uint64_t plan,std::uint64_t receipt) noexcept
{
    std::unique_ptr<DenseSweepModel> output;
    locked([&](auto& r)->Word {
        const auto it=r.members.find(serial);
        if(it==r.members.end()||!it->second.identity.post) return 0;
        auto wire=std::move(it->second.readDense);
        if(!wire||wire->run!=run||wire->generation!=generation||wire->pinkPlan!=plan||wire->pinkReceipt!=receipt)return 0;
        std::unique_ptr<DenseSweepModel> model(new(std::nothrow) DenseSweepModel);
        if(model&&decodeDenseSweep(*wire,*model))output=std::move(model);
        return 1;
    });
    return output;
}
std::unique_ptr<NativeAddedPoints> takeAddedPoints (Word serial, const NativeResult& p) noexcept
{
    std::unique_ptr<NativeAddedPoints> output;
    locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (serial);
        if (it == r.members.end() || ! it->second.identity.post) return 0;
        auto read = std::move (it->second.readAdded);
        if (read && read->run == p.run && read->generation == p.generation
            && read->plan == p.plan && read->receipt == p.receipt) output = std::move (read);
        return 1;
    });
    return output;
}
