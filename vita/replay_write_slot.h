#pragma once

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <sys/types.h>

// The publisher owns this slot until submit, the worker until completion.
// The completion barrier also returns ownership of the live descriptor.
struct ReplayWriteSlot {
    static constexpr size_t capacity = 8192;

    struct Result {
        size_t written = 0;
        int error = 0;
    };

    bool prepare(int descriptor, const void *source, size_t bytes)
    {
        if (descriptor < 0 || !source || bytes == 0 || bytes > payload.size())
            return false;
        fd = descriptor;
        length = bytes;
        std::memcpy(payload.data(), source, bytes);
        result = {};
        return true;
    }

    void execute(ssize_t (*write_bytes)(int, const void *, size_t))
    {
        while (result.written < length) {
            const size_t remaining = length - result.written;
            const auto transferred = write_bytes(fd, payload.data() + result.written, remaining);
            if (transferred < 0) {
                result.error = errno ? errno : EIO;
                return;
            }
            if (transferred == 0 || static_cast<size_t>(transferred) > remaining) {
                result.error = EIO;
                return;
            }
            result.written += static_cast<size_t>(transferred);
        }
    }

    Result result;

private:
    int fd = -1;
    size_t length = 0;
    std::array<unsigned char, capacity> payload;
};
