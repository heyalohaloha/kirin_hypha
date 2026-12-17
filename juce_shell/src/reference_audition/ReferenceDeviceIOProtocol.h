#pragma once
#include <cerrno>
#include <cstdint>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hypha::device_io
{
enum class Op : std::uint32_t { descriptorStat, pathStat, read };
struct Request { Op op; std::int32_t size; std::int64_t offset; };
constexpr int chunk = 65536;

// The client supplies a deadline and shutdown flag. The helper has a private socket.
template <class Active>
bool transfer (int fd, void* bytes, size_t size, bool send, Active active)
{
    auto* p = static_cast<char*> (bytes);
    while (size && active())
    {
        const auto n = send ? ::write (fd, p, size) : ::read (fd, p, size);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n <= 0) return false;
        p += n;
        size -= static_cast<size_t> (n);
    }
    // A blocking syscall can return success shortly after the owner retired
    // the read. Finishing the byte count alone is not a current receipt.
    return size == 0 && active();
}
}
