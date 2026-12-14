# xoutbox-submit

A Linux C99 submission helper for the optional **Leet RFC 0002 — XOUTBOXSENT**
extension to [Leet RFC 0001 — XOUTBOX](https://rfc.mq.consulting/rfc-0001.html).
One executable serves Courier-IMAP and [dovecot-xoutbox](https://github.com/hholst80/dovecot-xoutbox).
It submits to a local sendmail-compatible MTA and files a private copy
in Maildir only when the client enables server filing.
Basic XOUTBOX submission can use a different submission program.

## Build

```sh
make
sudo make install
```

The Makefile builds with `-std=c99` and Linux interfaces including
`getrandom` and `renameat2`. Override `LIBEXEC`, `CONFIG`, `SENDMAIL` or
`DESTDIR` on the install command line. The default executable directory is
`/usr/local/libexec`. Keep the executable, configuration and their parent
directories under administrator control. Run as the unprivileged mailbox
owner. The helper rejects root and set-ID execution.

## Account configuration

Create `/etc/xoutbox.conf` with one whitespace-separated row per account.
The columns are authenticated username, authorized sender, private spool
directory and the sent Maildir's **new** directory.

```text
alice alice@example.org /srv/mail/alice/spool /srv/mail/alice/Maildir/.Sent/new
```

- Use unique login names. The first matching row selects the sender and paths.
- Pre-create the private spool with mode 0700 owned by the account's mail UID.
  Use one spool per account, outside IMAP-visible directories. Keep its
  destination fixed until all pending jobs are resolved.
- Provision the Sent Maildir on the same local filesystem as the spool.
  The helper uses an atomic rename and does not create mailbox directories.
  Point the destination at the mailbox advertised in XOUTBOXSENT.
- Use only trusted mail services. The helper trusts the calling process
  for the login identity. Do not expose it to untrusted users sharing
  the mail UID. Restrict access to both mailboxes and the spool.
- This version supports plain Maildir. Direct filing bypasses server-side
  quota accounting, storage encryption, compression and delivery hooks.
  Do not enable it where those features are required. Apply storage limits
  and monitor capacity separately.

## Server integration

Choose one entry point. The executable selects its interface by invocation
name. Do not combine it with another automatic filing or submission rule.

The IMAP server passes the connection's filing decision on **each call**.
Only `XOUTBOXSENT=1` requests a sent copy. An absent variable or `0` leaves
filing to the client. Other values stop submission before MTA handoff.
Never set this variable globally. Older helpers always filed a copy.
Upgrade both components together and remove any old static advertisement
before switching to the negotiated extension.

### Courier

```ini
OUTBOX=.Outbox
OUTBOX_SENT=.Sent
SENDMAIL=/usr/local/libexec/courier-submit
```

Courier supplies `AUTHENTICATED` and passes `-oi -t` with an optional
`-f sender`. The latter must match the login or the configured sender.
Keep `HEADERFROM` disabled to avoid modifying the stored copy.
Stock Courier supports submission only. For negotiated filing apply
[`courier/5.2.11.patch`](courier/5.2.11.patch) with `patch -p1` at the
root of the Debian courier 1.4.1 source tree and rebuild Courier-IMAP.
The patch supports the fixed destination `INBOX.Sent`. With the settings
above it advertises `XOUTBOXSENT=INBOX.Sent` automatically. Set up separate retention for Outbox,
for example by including `Outbox:1` in the existing `IMAP_EMPTYTRASH` list.

### Dovecot

The plugin's default path `/usr/local/libexec/xoutbox-submit` and the
explicit `dovecot-submit` entry point both accept the Dovecot username
as their only argument. Check for an existing custom adapter before
installing the helper at the default path. When the plugin provides
`XOUTBOX_SIZE`, the helper rejects incomplete input before MTA handoff.
Courier and older plugins do not provide this length check.
Add the following to the applicable IMAP service configuration.

```text
protocol imap {
  imap_capability {
    "XOUTBOXSENT=Sent" = yes
  }
}
```

For either server, configure outbox cleanup, periodic recovery and owner
notifications before advertising the capability. Check the authenticated
capability list. After login and before mailbox selection, the client can
send `ENABLE XOUTBOXSENT`. It must see both `* ENABLED XOUTBOXSENT` and
tagged `OK` before it leaves filing to the server on this connection.
Pending filing requests keep their original decision after disconnect.

## Submission and recovery

The helper accepts a single simple From address, optionally with a display
name, that matches the configured sender exactly. A Sender field must
also match. Folded sender fields and Resent-* fields are rejected.
The message must have a nonempty To, Cc or Bcc field. The MTA handles
address parsing, recipient policy and removal of Bcc from transmitted mail.
Use a trusted MTA with those semantics. The private sent copy retains Bcc.

The helper stages the original message before invoking
`/usr/sbin/sendmail -oi -t -f <configured sender>`. Exit zero means the MTA
accepted the message. With filing enabled it also means that a sent copy
or recoverable filing job exists.
Final delivery can fail later. A nonzero result does not rule out prior
acceptance. **Never automatically resubmit after an error.**

Run recovery periodically for each account as its mail UID, for example
from a systemd timer or cron.

```sh
/usr/local/libexec/xoutbox-submit recover alice
```

| File suffix | Meaning | Recovery action |
|---|---|---|
| `.prepared` | Input was being written | Inspect and remove abandoned partial input |
| `.submitting` | Handoff result uncertain | Check MTA records manually |
| `.accepted` | MTA accepted the message | Retry filing only |

Recovery never calls the MTA. It takes an exclusive spool lock and
reports a nonzero result if busy or if jobs need attention. A normal
MTA rejection removes the staged file. Each attempt uses a new random
identifier, even for identical messages. An atomic move consumes the
pending file so later recovery cannot publish it again.
If the rename succeeds but a directory sync fails, the helper reports
an error. The MTA has already accepted the message. Inspect Sent and
the spool before taking any action.

The mail service operator must monitor errors, resolve uncertain outcomes
and notify account owners of persistent filing failures. The helper does
not send these notifications or delete OUTBOX messages.

With XOUTBOXSENT enabled, the Courier patch and current Dovecot plugin
remove the new OUTBOX copy immediately after committing it. This also
applies when a durable filing job is waiting for recovery. Keep scheduled
cleanup for interrupted commands and cleanup failures. Without ENABLE,
submission follows the usual outbox retention policy. MTA handoff and
the local filesystem do not share an atomic transaction.

## Tests

Run `make test` as an ordinary user with Python 3.10+ and a C compiler.
The tests substitute a local MTA and cover rejection, interruption,
duplicate intentional submissions and recovery. For integration tests,
check out dovecot-xoutbox alongside this repository and run in disposable
containers with Docker BuildKit.

```sh
for server in courier dovecot postfix; do
    docker build --build-context plugin=../dovecot-xoutbox \
        -f tests/Dockerfile --target "$server" -t "submit-test:$server" .
    docker run --rm --network none "submit-test:$server"
done
```

The Courier test uses stock Courier by default. To test the patched server,
run the same image with your rebuilt Debian binary mounted at `/patched-imapd`.

```sh
docker run --rm --network none -v "$PWD/libs/imap/imapd:/patched-imapd:ro" submit-test:courier
```

Run this command from the built Courier source tree.
The IMAP tests simulate MTA acceptance. A separate offline Postfix test
checks local maildrop and the private copy. No external delivery occurs.
The offline Postfix pickup warning is expected.

## License

[MIT](LICENSE)
