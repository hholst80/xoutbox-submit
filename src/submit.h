/* SPDX-License-Identifier: MIT */
#ifndef XOUTBOX_SUBMIT_H
#define XOUTBOX_SUBMIT_H

#include <stdio.h>
#include <sysexits.h>

struct account {
    const char *sender;
    const char *spool;
    const char *sent;
};

int save_message(FILE *out, const char *sender);
int submit(const struct account *account);
int recover(const struct account *account);

#endif
