import imaplib
import subprocess
import sys
from pathlib import Path

b = Path("/tmp/testuser")
if sys.argv[1] == "courier":
    for sub in ("cur", "new", "tmp"):
        (b / "Maildir" / sub).mkdir(parents=True)
    m = imaplib.IMAP4_stream("/usr/bin/imapd /tmp/testuser/Maildir")
    out, sent, drafts = "INBOX.Outbox", "INBOX.Sent", "INBOX.Drafts"
    m.create(out)
else:
    m = imaplib.IMAP4("127.0.0.1")
    m.login("lab", "local-only")
    out, sent, drafts = "OUTBOX", "Sent", "Drafts"
cap = m.capability()[1][0].decode()
print(cap, flush=True)
assert "XOUTBOXSENT=" + sent in cap and "OUTBOX=" + out in cap
for box in (sent, drafts):
    assert m.create(box)[0] == "OK"


def count(box):
    return int(m.select(box)[1][0])


def check(o, s, n):
    actual = (count(out), count(sent), len((b / "mta.log").read_text().splitlines()))
    print("outbox/sent/accepted", actual, flush=True)
    assert actual == (o, s, n)


msg = b"From: alias@example.invalid\r\nTo: b@example.invalid\r\nSubject: test\r\n\r\nbody\r\n"
m.append(drafts, None, None, msg)
assert m.append(out, None, None, msg)[0] == "OK"
check(1, 1, 1)
m.select(drafts)
assert m.copy("1", out)[0] == "OK"
check(2, 2, 2)
(b / "reject").touch()
assert m.append(out, None, None, msg)[0] == "NO"
check(2, 2, 2)
(b / "reject").unlink()
d = b / "Maildir/.Sent/new"
d.rename(d.parent / "offline")
m.select(drafts)
assert m.uid("COPY", "1", out)[0] == "OK"
print("UID COPY", m.response("COPYUID"))
assert len(list((b / "spool").glob("*.accepted"))) == 1
(d.parent / "offline").rename(d)
check(3, 2, 3)
# A separate maintenance session performs cleanup before the retry.
if sys.argv[1] == "courier":
    admin = imaplib.IMAP4_stream("/usr/bin/imapd /tmp/testuser/Maildir")
else:
    admin = imaplib.IMAP4("127.0.0.1")
    admin.login("lab", "local-only")
admin.select(out)
assert admin.store("1:3", "+FLAGS", "(\\Deleted)")[0] == "OK"
assert admin.expunge()[0] == "OK"
admin.logout()
check(0, 2, 3)
for _ in range(2):
    subprocess.run(
        ["/usr/local/libexec/xoutbox-submit", "recover", "lab"],
        check=True,
        **(
            {"user": 1000, "group": 1000, "extra_groups": []}
            if sys.argv[1] == "dovecot"
            else {}
        )
    )
check(0, 3, 3)
assert not list((b / "spool").glob("*.accepted"))
m.logout()
print("IMAP and filing recovery passed")
