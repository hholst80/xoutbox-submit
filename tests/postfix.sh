#!/bin/sh
# Use only in a disposable Debian container with Postfix stopped.
set -eu
postfix check
make install
mkdir -p /tmp/testuser/spool /tmp/testuser/Maildir/.Sent/new
chmod 700 /tmp/testuser/spool
chown -R 1000:1000 /tmp/testuser
echo 'lab alias@example.invalid /tmp/testuser/spool /tmp/testuser/Maildir/.Sent/new' >/etc/xoutbox.conf
printf 'From: alias@example.invalid\nTo: a@example.invalid\nBcc: b@example.invalid\nSubject: filing\n\ntest\n' |
    XOUTBOXSENT=1 setpriv --reuid=1000 --regid=1000 --clear-groups /usr/local/libexec/dovecot-submit lab
set -- /var/spool/postfix/maildrop/*
test "$#" = 1
postcat "$1" | grep -q 'b@example.invalid'
grep -q '^Bcc: b@example.invalid' /tmp/testuser/Maildir/.Sent/new/*
echo 'Postfix maildrop and private Bcc copy verified'
