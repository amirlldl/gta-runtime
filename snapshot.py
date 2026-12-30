"""Refresh a read-only Git snapshot disc for Geek on the host."""
import hashlib
from pathlib import Path
import astra_git

REPO = "amirlldl/gta-runtime"
SOURCE_SHA256 = "fc25f3a591da7a99619e2b3137277acaa194cc5584fa52e4272d6dba044991d2"
DISC = Path(__file__).resolve().with_name("git-snapshot.iso")


def refresh():
    astra_git.add(REPO, "gta.c")
    data = (astra_git.CACHE / "packs" / (REPO + ".apkg")).read_bytes()
    if hashlib.sha256(data[800:]).hexdigest() != SOURCE_SHA256:
        raise ValueError("Runtime has changed. Check its source before updating the approved hash.")
    if DISC.exists() and DISC.read_bytes() == data.ljust(2097152, b"\0"):
        print("Snapshot already current.")
        return
    temporary = DISC.with_suffix(".tmp")
    with temporary.open("xb") as file:
        file.write(data)
        file.truncate(2097152)
    temporary.replace(DISC)
    print("Snapshot ready:", DISC)


if __name__ == "__main__":
    refresh()
