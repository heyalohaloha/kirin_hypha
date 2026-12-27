#include "../../src/signal/ProductAutoTerminalReceipt.h"
#include <cassert>
#include <string_view>
int main() {
    using hypha::signal_product::terminalReceiptNote;
    for (unsigned i=0; i<32; ++i) {
        bool same=i&1, end=i&2, accept=i&4, old=i&8, now=i&16;
        auto* action=terminalReceiptNote(same,end,accept,old,now);
        if (!same || !end) { assert(action==nullptr); continue; }
        assert(action!=nullptr);
        std::string_view s=action;
        if (!accept) assert(s=="terminal_export_owner_rejected");
        else if (old) assert(s=="terminal_export_token_preexisting");
        else if (now) assert(s=="terminal_export_token_created_in_memory");
        else assert(s=="terminal_export_token_not_created");
    }
}
