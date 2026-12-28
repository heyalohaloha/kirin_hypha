// KirinHyphaProcessorBase class-scope declarations, editor message thread only.
bool takeWatchViewRequest (std::uint64_t id, bool optIn, std::uint64_t&, hypha::watch::ViewCodes&, bool& invalid);
void ackWatchViewRequest (std::uint64_t id, std::uint64_t ticket, std::uint8_t code);
hypha::watch::CurrentAck confirmCurrentWatchViewRequest (std::uint64_t id, std::uint64_t ticket,
    std::uint64_t authority, std::uint64_t engine, hypha::watch::ViewCodes exact);
std::uint64_t watchViewEngineGeneration() const noexcept
{ return writesEnabled.load (std::memory_order_acquire) ? liveCompare.formatGeneration.load (std::memory_order_acquire) : 0; }
bool confirmWatchViewRequest (std::uint64_t id, std::uint64_t ticket, std::uint64_t authority,
                              std::uint64_t engine, hypha::watch::ViewCodes actual);
