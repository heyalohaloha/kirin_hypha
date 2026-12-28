// Included once by ProductRegistry.cpp. The POST module owns the one book;
// PRE reaches it through Module::confirmedBuffer. Message thread only: no
// processBlock, V1 dispatch or RT revoke ever calls this export.
#include <mutex>
extern "C" HYPHA_SIGNAL_EXPORT std::uint32_t kirin_hypha_product_confirmed_buffer_v1 (
    unsigned op, const hypha::signal_product::confirmed_buffer::Request* in,
    std::uint64_t* identity, std::size_t size) noexcept
{
    using namespace hypha::signal_product::confirmed_buffer;
    static std::mutex lock;
    static Book book;
    Word ignored {};
    auto& out = identity ? *identity : ignored;
    out = 0;
    const std::uint32_t failed = op == opPeek ? unreadable : 0;
    if (size != sizeof (Request)) return failed;
    try
    {
        const std::unique_lock<std::mutex> hold (lock, std::try_to_lock);
        if (! hold.owns_lock()) return failed;
        if (op == opPeek) return book.peek (out);
        // Every change is published here, before the caller learns of it.
        const struct Publish { const Book& b; ~Publish() { published.store (b.identity()); } } publish { book };
        if (op == opWithdraw) { book.withdraw(); return 1; }
        if (! in) return 0;
        if (op == opConfirm) return book.confirm (*in) ? in->frames : 0;
        return op == opRead ? book.read (*in, out) : 0;
    }
    catch (...) { return failed; }
}
