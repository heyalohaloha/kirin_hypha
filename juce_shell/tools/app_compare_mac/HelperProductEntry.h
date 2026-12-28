#pragma once

#include "HelperProductBootstrap.h"

namespace hypha::app_compare::mac
{
// The actual product receiver must already have the isolated protocol reader
// and owner prepared. The legacy QA session is not a product receiver, and
// no default implementation advertises readiness.
class ProductControlReceiver
{
public:
    virtual ~ProductControlReceiver() = default;
    virtual bool canAcceptPrivateControl() const noexcept = 0;

    // Private fd and authenticated offer only. This is not a start-capture command,
    // product selection, or system permission. The receiver owns its separate
    // admission of those operations and must stop on lost connection.
    virtual int runAuthenticatedControl(int fd, PostHelperHello authenticated) noexcept = 0;
};

inline int runProductHelperEntry(int argc, const char* const* argv,
                                 ProductControlReceiver* receiver) noexcept
{
    constexpr int unavailable = 78;
    if (! matchProductBootstrapArguments(argc, argv)
        || ! receiver || ! receiver->canAcceptPrivateControl())
        return unavailable;
    PostHelperHello accepted {};
    if (! replyToProductBootstrap(argc, argv, accepted))
        return unavailable;
    return receiver->runAuthenticatedControl(3, accepted);
}
}
