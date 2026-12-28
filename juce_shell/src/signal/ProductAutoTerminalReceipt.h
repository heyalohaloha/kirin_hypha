#pragma once
namespace hypha::signal_product {
inline const char* terminalReceiptNote (bool samePress, bool terminal, bool accepted,
                                       bool previousToken, bool currentToken) noexcept
{
    if (!samePress || !terminal) return nullptr;
    if (!accepted) return "terminal_export_owner_rejected";
    if (previousToken) return "terminal_export_token_preexisting";
    return currentToken ? "terminal_export_token_created_in_memory" : "terminal_export_token_not_created";
}
}
