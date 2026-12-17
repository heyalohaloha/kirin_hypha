#include "../src/reference_audition/ReferenceDeviceIOProtocol.h"
#include <fcntl.h>
#include <signal.h>

int main (int argc, char** argv)
{
    using namespace hypha::device_io;
    if (argc != 2) return 1;
    sigset_t term;
    sigemptyset (&term);
    sigaddset (&term, SIGTERM);
    if (::signal (SIGTERM, SIG_DFL) == SIG_ERR || ::sigprocmask (SIG_UNBLOCK, &term, nullptr) != 0) return 1;
    const auto active = [] { return true; };
    int file = -1;
    Request request {};
    char data[chunk];
    while (transfer (STDIN_FILENO, &request, sizeof request, false, active))
    {
        struct stat info {};
        int result = -1;
        if (request.op == Op::pathStat)
            result = ::lstat (argv[1], &info);
        else
        {
            if (file < 0) file = ::open (argv[1], O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
            if (request.op == Op::descriptorStat && file >= 0)
                result = ::fstat (file, &info);
            else if (request.op == Op::read && file >= 0 && request.offset >= 0
                     && request.size > 0 && request.size <= chunk)
                result = static_cast<int> (::pread (file, data, static_cast<size_t> (request.size), request.offset));
        }
        if (!transfer (STDIN_FILENO, &result, sizeof result, true, active)) return 1;
        if (result < 0) continue;
        if (request.op == Op::read)
        {
            if (!transfer (STDIN_FILENO, data, static_cast<size_t> (result), true, active)) return 1;
        }
        else if (!transfer (STDIN_FILENO, &info, sizeof info, true, active)) return 1;
    }
    return 0;
}
