/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

int __real_fsync(int fd);

/* Fail only the sync of the published Maildir directory. The private
   spool and its files must still reach disk before MTA handoff. */
int __wrap_fsync(int fd)
{
    struct stat target, current;
    if (stat("fail-sync", &target) == 0 && fstat(fd, &current) == 0 &&
        target.st_dev == current.st_dev && target.st_ino == current.st_ino) {
        errno = EIO;
        return -1;
    }
    return __real_fsync(fd);
}
