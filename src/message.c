/* SPDX-License-Identifier: MIT */
#include "submit.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

/* Accept a bare address or a simple display name and one angle address.
   Leave recipient parsing and removal of Bcc on the wire to sendmail -t. */
static int authorized(char *value, const char *sender)
{
    char *lt = strchr(value, '<');
    if (!lt)
        return !strcmp(value, sender);
    for (char *p = value; p < lt; ++p)
        if (strchr("@,;:()<>\\", *p))
            return 0;
    size_t n = strlen(sender);
    return !strncmp(lt + 1, sender, n) && !strcmp(lt + 1 + n, ">");
}

int save_message(FILE *out, const char *sender)
{
    char line[1002];
    int from = 0, recipients = 0, previous = 0;
    for (;;) {
        if (!fgets(line, sizeof line, stdin))
            return ferror(stdin) ? EX_IOERR : EX_DATAERR;
        size_t n = strlen(line);
        if (!n || line[n - 1] != '\n')
            return EX_DATAERR;
        if (fwrite(line, 1, n, out) != n)
            return EX_IOERR;
        line[--n] = 0;
        if (n && line[n - 1] == '\r')
            line[--n] = 0;
        if (!n)
            break;
        for (size_t i = 0; i < n; ++i)
            if (iscntrl((unsigned char)line[i]) && line[i] != '\t')
                return EX_DATAERR;
        if (*line == ' ' || *line == '\t') {
            if (!previous)
                return EX_DATAERR;
            continue;
        }
        char *value = strchr(line, ':');
        if (!value || value == line)
            return EX_DATAERR;
        *value++ = 0;
        for (char *p = line; *p; ++p)
            if (*p < 33 || *p > 126)
                return EX_DATAERR;
        while (*value == ' ' || *value == '\t')
            ++value;
        char *end = value + strlen(value);
        while (end > value && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        if (!strncasecmp(line, "Resent-", 7))
            return EX_DATAERR;
        previous = 1;
        if (!strcasecmp(line, "From") || !strcasecmp(line, "Sender")) {
            if (!authorized(value, sender))
                return EX_NOPERM;
            if (!strcasecmp(line, "From"))
                ++from;
            previous = 0;
        } else if (!strcasecmp(line, "To") || !strcasecmp(line, "Cc") ||
                   !strcasecmp(line, "Bcc")) {
            recipients |= *value != 0;
        }
    }
    if (from != 1 || !recipients)
        return EX_DATAERR;
    char buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, stdin)) > 0) {
        if (fwrite(buf, 1, n, out) != n)
            return EX_IOERR;
    }
    return ferror(stdin) ? EX_IOERR : 0;
}
