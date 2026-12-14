#!/bin/sh
set -eu
mkdir -p /tmp/testuser/spool
chmod 700 /tmp/testuser/spool
chown -R 1000:1000 /tmp/testuser
install -m 755 tests/mta /tmp/testuser/mta
echo 'lab alias@example.invalid /tmp/testuser/spool /tmp/testuser/Maildir/.Sent/new' >/etc/xoutbox.conf
if [ "$1" = courier ]; then
    imapd --version
    export OUTBOX=.Outbox SENDMAIL=/usr/local/libexec/courier-submit
    export AUTHADDR=alias@example.invalid AUTHENTICATED=lab HOME=/tmp/testuser
    export IMAP_CAPABILITY='IMAP4rev1 UIDPLUS'
    if [ -x /patched-imapd ]; then
        install -m 755 /patched-imapd /usr/bin/imapd
        export OUTBOX_SENT=.Sent
    fi
    exec setpriv --reuid=1000 --regid=1000 --clear-groups python3 tests/imap.py courier
fi
dovecot -c "$PWD/tests/dovecot.conf"
python3 tests/imap.py dovecot
