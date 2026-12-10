/* the files of the log guard: a log's copy and its first byte */
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>

#include "apps/supervisor/log_copy.h"

/* One file into another (overwritten), from the byte at `skip` to its end as it is when the copy gets there, but never
 * more than most bytes. Returns the bytes copied, -1 if the copy is not complete (it is removed then). */
long long guard_copy(const char* from, const char* to, long long skip, long long most)
{
    static char b[8192];
    long long done = 0;
    int in, out, bad = 0;
    in = open(from, O_RDONLY);
    if (in < 0)
        return -1;
    if (skip > 0 && lseek(in, (off_t)skip, SEEK_SET) != (off_t)skip) {
        close(in);
        return -1;
    }
    out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (out < 0) {
        close(in);
        return -1;
    }
    while (done < most) {
        size_t want = most - done < (long long)sizeof(b) ? (size_t)(most - done) : sizeof(b);
        ssize_t r = read(in, b, want);
        if (r == 0)
            break;
        if (r < 0 || write(out, b, (size_t)r) != r) {
            bad = 1;
            break;
        }
        done += r;
    }
    close(out);
    close(in);
    if (bad) {
        unlink(to);
        return -1;
    }
    return done;
}

// the file's first byte: 1 = a zero byte, 0 = anything else, -1 = it could not be read now
int guard_gap(const char* name)
{
    char c = 0;
    int fd = open(name, O_RDONLY);
    ssize_t r;
    if (fd < 0)
        return -1;
    r = read(fd, &c, 1);
    close(fd);
    return r != 1 ? -1 : c == 0;
}
