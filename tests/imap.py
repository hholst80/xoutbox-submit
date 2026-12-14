import imaplib
import subprocess
import sys
from pathlib import Path

b = Path("/tmp/testuser")


def connect():
    if sys.argv[1] == "courier":
        return imaplib.IMAP4_stream("/usr/bin/imapd /tmp/testuser/Maildir")
    client = imaplib.IMAP4("127.0.0.1")
    client.login("lab", "local-only")
    return client


if sys.argv[1] == "courier":
    for sub in ("cur", "new", "tmp"):
        (b / "Maildir" / sub).mkdir(parents=True)
    m = connect()
    out, sent, drafts = "INBOX.Outbox", "INBOX.Sent", "INBOX.Drafts"
    m.create(out)
else:
    m = connect()
    out, sent, drafts = "OUTBOX", "Sent", "Drafts"
cap = m.capability()[1][0].decode()
print(cap, flush=True)
msg = b"From: alias@example.invalid\r\nTo: b@example.invalid\r\nSubject: test\r\n\r\nbody\r\n"
if sys.argv[1] == "courier" and not Path("/patched-imapd").exists():
    assert "XOUTBOXSENT=" not in cap
    assert m._simple_command("ENABLE", "XOUTBOXSENT")[0] == "OK"
    assert b"XOUTBOXSENT" not in m.response("ENABLED")[1]
    assert m.create(sent)[0] == "OK"
    assert m.append(out, None, None, msg)[0] == "OK"
    assert m.select(sent)[1] == [b"0"]
    assert len((b / "mta.log").read_text().splitlines()) == 1
    m.logout()
    print("Stock Courier submitted without filing")
    sys.exit(0)
assert "XOUTBOXSENT=" + sent in cap and "OUTBOX=" + out in cap
assert m._simple_command("ENABLE", "XOUTBOXSENT")[0] == "OK"
assert m.response("ENABLED")[1] == [b"XOUTBOXSENT"]
for box in (sent, drafts):
    assert m.create(box)[0] == "OK"


def count(box):
    return int(m.select(box)[1][0])


def check(o, s, n):
    actual = (count(out), count(sent), len((b / "mta.log").read_text().splitlines()))
    print("outbox/sent/accepted", actual, flush=True)
    assert actual == (o, s, n)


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
admin = connect()
assert admin._simple_command("ENABLE", "XOUTBOXSENT=" + sent)[0] == "OK"
assert b"XOUTBOXSENT" not in admin.response("ENABLED")[1]
admin.select(out)
assert admin.store("1:3", "+FLAGS", "(\\Deleted)")[0] == "OK"
assert admin.expunge()[0] == "OK"
assert admin.append(out, None, None, msg)[0] == "OK"
admin.logout()
check(1, 2, 4)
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
check(1, 3, 4)
assert not list((b / "spool").glob("*.accepted"))
m.logout()
with connect() as fresh:
    assert fresh.append(out, None, None, msg)[0] == "OK"
    assert fresh.select(sent)[1] == [b"3"]
    assert len((b / "mta.log").read_text().splitlines()) == 5
    assert not list((b / "spool").iterdir())
print("IMAP and filing recovery passed")
