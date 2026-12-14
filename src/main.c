/* SPDX-License-Identifier: MIT */
#include "submit.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int run(const char *user, const char *envelope, int repair)
{
    FILE *f = fopen(CONFIG, "re");
    if (!f) {
        perror(CONFIG);
        return EX_CONFIG;
    }
    char *line = NULL;
    size_t size = 0;
    int status = EX_NOPERM;
    while (getline(&line, &size, f) >= 0) {
        const char *sep = " \t\r\n";
        const char *id = strtok(line, sep);
        if (!id || id[0] == '#' || strcmp(id, user))
            continue;
        struct account a;
        a.sender = strtok(NULL, sep);
        a.spool = strtok(NULL, sep);
        a.sent = strtok(NULL, sep);
        if (!a.sender || a.sender[0] == '-' || !strchr(a.sender, '@') ||
            !a.spool || a.spool[0] != '/' || !a.sent || a.sent[0] != '/' ||
            strtok(NULL, sep)) {
            status = EX_CONFIG;
            break;
        }
        /* Courier uses the login as -f if AUTHADDR is unset. The
           administrator's mapping always selects the outgoing sender. */
        if (envelope && strcmp(envelope, user) && strcmp(envelope, a.sender))
            break;
        status = repair ? recover(&a) : submit(&a);
        break;
    }
    free(line);
    fclose(f);
    if (status != 0)
        fprintf(stderr, "xoutbox: operation failed (%d)\n", status);
    return status;
}

int main(int argc, char **argv)
{
    umask(077);
    if (geteuid() == 0 || getuid() != geteuid() || getgid() != getegid()) {
        fputs("Run as the unprivileged mailbox owner\n", stderr);
        return EX_NOPERM;
    }
    const char *name = strrchr(argv[0], '/');
    name = name ? name + 1 : argv[0];
    if (!strcmp(name, "courier-submit")) {
        const char *id = getenv("AUTHENTICATED");
        if (!id || !*id || (argc != 3 && argc != 5) ||
            strcmp(argv[1], "-oi") || strcmp(argv[2], "-t") ||
            (argc == 5 && strcmp(argv[3], "-f")))
            return EX_NOPERM;
        return run(id, argc == 5 ? argv[4] : NULL, 0);
    }
    if (argc == 2 && (!strcmp(name, "dovecot-submit") ||
                      !strcmp(name, "xoutbox-submit")))
        return run(argv[1], NULL, 0);
    if (!strcmp(name, "xoutbox-submit") && argc == 3 &&
        !strcmp(argv[1], "recover"))
        return run(argv[2], NULL, 1);
    return EX_USAGE;
}
