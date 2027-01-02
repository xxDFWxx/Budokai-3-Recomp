"""Tests for afs_entries.py with a made-up archive (no game data): python3 test_afs_entries.py"""
import os, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))


def run(*a):
    p = subprocess.run([sys.executable, os.path.join(HERE, "afs_entries.py"), *a], capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr


passed = failed = 0


def check(ok, what):
    global passed, failed
    passed, failed = passed + bool(ok), failed + (not ok)
    if not ok:
        print("FAIL", what)


with tempfile.TemporaryDirectory() as d:
    parts = [b"#AAA" + b"a" * 96, b"", b"\1\2BC" + b"b" * 10]
    table, body, at = b"", b"", 2048
    for p in parts:
        table += struct.pack("<2I", at if p else 0, len(p))
        if p:
            body += p.ljust(2048, b"\0")
            at += 2048
    afs = os.path.join(d, "t.afs")
    data = (b"AFS\0" + struct.pack("<I", len(parts)) + table).ljust(2048, b"\0") + body
    open(afs, "wb").write(data)
    rc, out, _ = run(afs)
    check(rc == 0 and out.splitlines() == ["#0\t100\t#AAA", "#1\t0\t(empty)", "#2\t14\t..BC"], "list")
    check(run(afs, "1-9")[1].splitlines() == ["#1\t0\t(empty)", "#2\t14\t..BC"], "range stops at the last entry")
    check(run(afs, "2")[1].splitlines() == ["#2\t14\t..BC"], "one entry")
    one = os.path.join(d, "one")
    check(run(afs, "--copy", "2", one)[0] == 0 and open(one, "rb").read() == parts[2], "copy")
    check(run(afs, "--copy", "#0", one)[0] != 0 and open(one, "rb").read() == parts[2], "never overwrites")
    check("doesn't exist" in run(afs, "--copy", "3", one + "x")[2], "no such entry")
    bad = os.path.join(d, "bad")
    open(bad, "wb").write(b"RIFF0000")
    check("not an AFS archive" in run(bad)[2], "not an archive")
    open(bad, "wb").write(b"AFS\0" + struct.pack("<I", 9999))
    check("cut off" in run(bad)[2], "short table")
    check(open(afs, "rb").read() == data, "the archive is unchanged")
print(f"{passed} passed, {failed} failed")
sys.exit(1 if failed else 0)
