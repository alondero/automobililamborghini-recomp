#pragma once

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace lambo::log {

// Send a standard descriptor to a file, replacing its old contents. dup2 swaps
// the descriptor in one step. freopen closes it first, so a file that another
// thread opens in that gap can take its number; Android 11 and later end the
// process when freopen then claims it.
inline bool redirect(int standard_fd, const char* path) {
    const int file = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (file < 0) return false;
    if (file == standard_fd) return true;
    int redirected;
    do {
        redirected = ::dup2(file, standard_fd);
    } while (redirected < 0 && errno == EINTR);
    ::close(file);
    return redirected == standard_fd;
}

}
