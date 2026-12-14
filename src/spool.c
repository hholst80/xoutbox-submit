/* SPDX-License-Identifier: MIT */
#include "submit.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define ID_LEN 32
#define ACCEPTED ".accepted"

static int open_spool(const struct account *a, int lock)
{
    int fd = open(a->spool, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    struct stat st;
    if (fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 077) ||
        flock(fd, lock | LOCK_NB)) {
        close(fd);
        return -1;
    }
    return fd;
}

static int new_id(char *id)
{
    static const char hex[] = "0123456789abcdef";
    uint8_t bytes[ID_LEN / 2];
    if (getrandom(bytes, sizeof bytes, 0) != sizeof bytes)
        return -1;
    for (size_t i = 0; i < sizeof bytes; ++i) {
        id[2*i] = hex[bytes[i] >> 4];
        id[2*i+1] = hex[bytes[i] & 15];
    }
    id[ID_LEN] = 0;
    return 0;
}

/* Return -1 if we cannot determine whether the MTA accepted the input. */
static int handoff(int input, const char *sender)
{
    pid_t pid;
    char *const args[] = { SENDMAIL, "-oi", "-t", "-f", (char *)sender, NULL };
    char *const env[] = { "PATH=/usr/bin:/bin", NULL };
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions))
        return EX_OSERR;
    int rc = posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO);
    if (rc == 0)
        rc = posix_spawn(&pid, SENDMAIL, &actions, NULL, args, env);
    posix_spawn_file_actions_destroy(&actions);
    if (rc)
        return EX_UNAVAILABLE;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Atomic same-filesystem move consumes the only pending name. An IMAP
   reader can rename new/ to cur/ without leaving a job to replay. */
enum filing { FILED, PENDING, UNCERTAIN };

static enum filing publish(int spool, const char *job, const struct account *a)
{
    int dest = open(a->sent, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dest < 0)
        return PENDING;
    char name[64];
    snprintf(name, sizeof name, "%.*s.xoutbox", ID_LEN, job);
    enum filing result = FILED;
    if (renameat2(spool, job, dest, name, RENAME_NOREPLACE) < 0) {
        result = PENDING;
    } else if (fsync(dest) || fsync(spool)) {
        fprintf(stderr, "xoutbox: check durability of sent copy %s\n", name);
        result = UNCERTAIN;
    }
    close(dest);
    return result;
}

static int check_size(int fd)
{
    const char *expected = getenv("XOUTBOX_SIZE");
    /* Courier and older plugins do not supply a byte count. */
    if (!expected)
        return 0;
    struct stat st;
    if (fstat(fd, &st))
        return EX_IOERR;
    char actual[32];
    snprintf(actual, sizeof actual, "%" PRIdMAX, (intmax_t)st.st_size);
    if (strcmp(actual, expected)) {
        fputs("xoutbox: input length mismatch\n", stderr);
        return EX_DATAERR;
    }
    return 0;
}

static int process(int spool, const struct account *a)
{
    const char *mode = getenv("XOUTBOXSENT");
    if (mode && strcmp(mode, "0") && strcmp(mode, "1"))
        return EX_CONFIG;
    int file_sent = mode && !strcmp(mode, "1");
    char id[ID_LEN + 1], prepared[64], active[64], accepted[64];
    if (new_id(id) < 0)
        return EX_OSERR;
    snprintf(prepared, sizeof prepared, "%s.prepared", id);
    snprintf(active, sizeof active, "%s.submitting", id);
    snprintf(accepted, sizeof accepted, "%s" ACCEPTED, id);

    int fd = openat(spool, prepared, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0)
        return EX_CANTCREAT;
    FILE *out = fdopen(fd, "w+");
    if (!out) {
        close(fd);
        unlinkat(spool, prepared, 0);
        return EX_OSERR;
    }
    int status = save_message(out, a->sender);
    if (!status && fflush(out))
        status = EX_IOERR;
    if (!status)
        status = check_size(fd);
    if (!status && ((file_sent && fsync(fd)) || fseek(out, 0, SEEK_SET)))
        status = EX_IOERR;
    /* Without ENABLE, keep only an anonymous input file during handoff.
       No recovery job can ever publish this message. */
    if (!status && !file_sent) {
        status = unlinkat(spool, prepared, 0) ? EX_IOERR : handoff(fd, a->sender);
        fclose(out);
        return status < 0 ? EX_TEMPFAIL : status;
    }
    if (status || renameat2(spool, prepared, spool, active, RENAME_NOREPLACE)) {
        fclose(out);
        unlinkat(spool, prepared, 0);
        return status ? status : EX_IOERR;
    }
    if (fsync(spool)) {
        fclose(out);
        return EX_IOERR;
    }
    status = handoff(fd, a->sender);
    fclose(out);
    if (status < 0) {
        fprintf(stderr, "xoutbox: uncertain handoff %s\n", id);
        return EX_TEMPFAIL;
    }
    if (status != 0) {
        unlinkat(spool, active, 0);
        fsync(spool);
        return status;
    }
    if (renameat2(spool, active, spool, accepted, RENAME_NOREPLACE) ||
        fsync(spool)) {
        fprintf(stderr, "xoutbox: MTA accepted %s, check spool immediately\n", id);
        return EX_IOERR;
    }
    enum filing result = publish(spool, accepted, a);
    if (result != FILED)
        fprintf(stderr, "xoutbox: MTA accepted %s, check sent copy\n", id);
    /* Only a failed rename leaves a durable job for recovery. */
    return result == UNCERTAIN ? EX_IOERR : 0;
}

int submit(const struct account *a)
{
    int spool = open_spool(a, LOCK_SH);
    if (spool < 0)
        return EX_TEMPFAIL;
    int status = process(spool, a);
    close(spool);
    return status;
}

int recover(const struct account *a)
{
    int fd = open_spool(a, LOCK_EX);
    if (fd < 0)
        return EX_TEMPFAIL;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return EX_OSERR;
    }
    int status = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno)
                status = EX_IOERR;
            break;
        }
        const char *name = entry->d_name;
        if (strspn(name, "0123456789abcdef") != ID_LEN)
            continue;
        struct stat st;
        if (strcmp(name + ID_LEN, ACCEPTED) ||
            fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) ||
            !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
            st.st_nlink != 1 || publish(fd, name, a) != FILED) {
            fprintf(stderr, "xoutbox: inspect pending job %.*s\n", ID_LEN, name);
            status = EX_TEMPFAIL;
        }
    }
    closedir(dir);
    return status;
}
