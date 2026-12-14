import os
import shutil
import subprocess
import tempfile
from pathlib import Path

message = (
    b"From: User <alias@example.invalid>\r\nTo: b@example.invalid\r\n"
    b"Bcc: hidden@example.invalid\r\nSubject: test\r\n\r\nbody\r\n"
)


def test(base):
    uid = os.getuid() or 65534
    gid = os.getgid() or 65534
    base.chmod(0o755)
    home = base / "home"
    home.mkdir()
    spool = home / "spool"
    sent = home / "new"
    for path in (home, spool, sent):
        path.mkdir(mode=0o700, exist_ok=True)
        if not os.getuid():
            os.chown(path, uid, gid)
    config = base / "config"
    config.write_text(f"lab alias@example.invalid {spool} {sent}\n")
    config.chmod(0o644)
    mta = home / "mta"
    shutil.copyfile("tests/mta", mta)
    mta.chmod(0o755)
    shutil.copytree("src", base / "src")
    shutil.copy("Makefile", base)
    shutil.copy("tests/fail-sync.c", base)
    subprocess.run(
        [
            "make",
            "install",
            f"LIBEXEC={base}/bin",
            f"CONFIG={config}",
            f"SENDMAIL={mta}",
            "LDFLAGS=fail-sync.c -Wl,--wrap=fsync",
        ],
        cwd=base,
        check=True,
    )

    def run(program="dovecot-submit", args=("lab",), msg=message, ok=True, size=None, mode="1"):
        env = {"AUTHENTICATED": "lab"}
        if mode is not None:
            env["XOUTBOXSENT"] = mode
        if size is not None:
            env["XOUTBOX_SIZE"] = str(size)
        result = subprocess.run(
            [base / "bin" / program, *args],
            input=msg,
            check=False,
            cwd=home,
            env=env,
            stderr=subprocess.PIPE,
            **(
                {"user": uid, "group": gid, "extra_groups": []}
                if not os.getuid()
                else {}
            ),
        )
        assert (result.returncode == 0) == ok, (args, result.stderr)

    def repair(ok=True):
        run("xoutbox-submit", ("recover", "lab"), b"", ok, mode=None)

    def count():
        return (home / "mta.log").read_text().count("accepted")

    run(args=("unknown",), ok=False)
    run(msg=message[:-3], size=len(message), ok=False)
    run(size=len(message) - 1, ok=False)
    run(size="invalid", ok=False)
    run(mode="true", ok=False)
    assert not (home / "mta.log").exists()
    run("courier-submit", ("-oi", "-t", "-f", "other@example.invalid"), ok=False)
    for bad in (
        b"From: other@example.invalid\n" + message,
        b"Resent-To: x@example.invalid\n" + message,
        message.replace(b"alias@", b"spoof@"),
        b"broken\n",
    ):
        run(msg=bad, ok=False)
    (home / "reject").touch()
    run(ok=False)
    run(mode="0", ok=False)
    (home / "reject").unlink()
    run(mode="0")
    run("courier-submit", ("-oi", "-t"), mode=None)
    repair()
    assert count() == 2
    (home / "mta.log").unlink()
    assert not list(spool.iterdir()) and not list(sent.iterdir())
    run("xoutbox-submit", size=len(message))
    run("courier-submit", ("-oi", "-t", "-f", "alias@example.invalid"))
    assert count() == 2 and len(list(sent.iterdir())) == 2
    assert all(p.read_bytes() == message for p in sent.iterdir())
    sent.rename(home / "offline")
    run()
    repair(False)
    assert len(list(spool.glob("*.accepted"))) == 1
    (home / "offline").rename(sent)
    repair()
    repair()
    assert count() == 3 and len(list(sent.iterdir())) == 3
    (home / "fail-sync").symlink_to(sent)
    run(ok=False)
    (home / "fail-sync").unlink()
    repair()
    assert count() == 4 and len(list(sent.iterdir())) == 4
    assert not list(spool.iterdir())
    (home / "interrupt").touch()
    run(ok=False)
    repair(False)
    assert len(list(spool.glob("*.submitting"))) == 1
    assert count() == 5 and len(list(sent.iterdir())) == 4
    print(
        "Both entry points, authorization, rejection, recovery and uncertain handoff passed"
    )


with tempfile.TemporaryDirectory() as root:
    test(Path(root))
