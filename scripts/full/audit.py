#!/usr/bin/env python3
"""Fail the clean ARM build on identity state, secrets or missing boot prerequisites."""
import re
import sys
from pathlib import Path

EMPTY = (
    "home", "root/.ssh", "root/.gnupg", "etc/NetworkManager/system-connections",
    "etc/pacman.d/gnupg/private-keys-v1.d", "etc/credstore", "etc/credstore.encrypted",
    "var/lib/iwd", "var/lib/bluetooth", "var/lib/NetworkManager", "var/lib/gaze",
    "var/lib/y900-firstboot", "var/log/journal", "var/lib/systemd/coredump",
    "var/cache/pacman/pkg", "srv/http", "srv/ftp", "var/lib/droidloom",
)
ABSENT = (
    ".dockerenv", "root/.bash_history", "root/.python_history", "etc/shadow-",
    "var/lib/systemd/random-seed", "var/lib/systemd/credential.secret",
    "etc/ssh/ssh_host_*", "etc/NetworkManager/*.nmconnection", "etc/wpa_supplicant/*.conf",
    "etc/cryptsetup-keys.d/*", "etc/pacman.d/gnupg/secring.gpg",
    "etc/systemd/system/*.wants/sshd.*", "etc/systemd/system/*/sshd@*.service",
    "etc/sudoers.d/*nopasswd*", "etc/systemd/system/*/debug-shell.service",
)
NEEDED = (
    "usr/bin/pacman", "usr/bin/niri", "usr/bin/greetd", "usr/bin/sudo", "usr/bin/resize2fs",
    "usr/local/libexec/y900-full-firstboot", "usr/lib/systemd/system/y900-full-firstboot.service",
    "etc/pacman.d/dux-aarch64.mirrors", "etc/pacman.d/y900-device.mirrors",
    "etc/pacman.d/keys/dux-kidult226-pacman.asc", "etc/pacman.d/keys/y900-pacman.asc",
    "etc/skel/.local/libexec/tb522fu-power", "etc/skel/.local/libexec/tb522fu-media-key",
    "usr/local/libexec/tb522fu-greeter-light", "usr/local/libexec/tb522fu_display.py",
    "etc/skel/.config/niri/config.kdl", "etc/skel/.config/dms/settings.json",
)
SECRET = re.compile(rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----|gh[pousr]_[a-zA-Z0-9]{30,}|"
                    rb"github_pat_[a-zA-Z0-9_]{40,}|https?://[^/\s:]+:[^/\s@]+@|"
                    rb"(?im:^\s*(?:psk|password|privatekey|api[_-]?key)\s*=\s*[^\s#]{6,})")


# Personal paths and paired-device identifiers are not acceptable template defaults.
PERSONAL = re.compile(rb"/home/(?!USER\b)[a-zA-Z0-9_-]+|\b(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}\b|"
                      rb"\b(?:10|192\.168|172\.(?:1[6-9]|2\d|3[01]))\.(?:\d+\.){1,2}\d+\b|"
                      rb'(?i:"(?:token|password|secret|apiKey)"\s*:\s*"[^"]{3,})')


def check(root):
    if not root.is_dir() or root.resolve() == Path("/"):
        raise ValueError("expected a staged root")
    for rel in EMPTY:
        p = root / rel
        if p.is_symlink() or (p.exists() and (not p.is_dir() or any(p.iterdir()))):
            yield rel
    srv = root / "srv"
    if srv.is_symlink() or (srv.exists() and (not srv.is_dir() or
            any(p.name not in {"ftp", "http"} for p in srv.iterdir()))):
        yield "srv"
    for pattern in ABSENT:
        for path in root.glob(pattern):
            yield str(path.relative_to(root))
    for rel in ("etc/machine-id", "var/lib/dbus/machine-id"):
        path = root / rel
        if rel.startswith("var/") and path.is_symlink() and str(path.readlink()) == "/etc/machine-id":
            continue
        if path.is_symlink() or (path.exists() and path.read_bytes().strip() not in (b"", b"uninitialized")):
            yield rel
    for rel in NEEDED:
        if not (root / rel).is_file():
            yield f"missing {rel}"
    for rel, expected in (
        ("etc/tb522fu/board", "lenovo-tb522fu"),
        ("etc/y900-arch-root", "board=lenovo-tb522fu\nroot=arch"),
    ):
        if (root / rel).read_text().strip() != expected:
            yield rel
    unit = "y900-full-firstboot.service"
    link = root / "etc/systemd/system/multi-user.target.wants" / unit
    if not link.is_symlink() or str(link.readlink()) != f"/usr/lib/systemd/system/{unit}":
        yield "firstboot not enabled"
    if not list(root.glob("usr/lib/modules/*/modules.dep")):
        yield "missing kernel module index"
    try:
        pacman_conf = (root / "etc/pacman.conf").read_text()
    except OSError:
        pacman_conf = ""
    if "[y900-local]" in pacman_conf:
        yield "private repository"
    sections: list[tuple[str, list[str]]] = []
    current: tuple[str, list[str]] | None = None
    for raw in pacman_conf.splitlines():
        stripped = raw.strip()
        if stripped.startswith("#"):
            continue
        if stripped.startswith("[") and "]" in stripped:
            name = stripped[1:stripped.index("]")].strip()
            current = (name, [])
            sections.append(current)
        elif current is not None and stripped:
            current[1].append(stripped)
    names = [name for name, _ in sections]
    if "y900" in names or "y900-local" in names:
        yield "legacy or private repository"
    if "# BEGIN dux-repo-migrate" not in pacman_conf or "# END dux-repo-migrate" not in pacman_conf:
        yield "missing dux-repo-migrate markers"
    bodies = {name: body for name, body in sections}
    for repo in ("dux-aarch64", "y900-device"):
        if repo not in bodies:
            yield f"missing repository {repo}"
            continue
        body = bodies[repo]
        if "SigLevel = PackageRequired DatabaseRequired TrustedOnly" not in body:
            yield f"untrusted repository {repo}"
        if f"Include = /etc/pacman.d/{repo}.mirrors" not in body:
            yield f"missing mirror include for {repo}"
    official = {"core", "extra", "alarm", "aur", "multilib", "community"}
    positions = {name: index for index, name in enumerate(names)}
    for repo in ("dux-aarch64", "y900-device"):
        if repo in positions:
            for official_name in official & set(names):
                if positions[repo] > positions[official_name]:
                    yield f"repository {repo} after {official_name}"
    passwd = (root / "etc/passwd").read_text().splitlines()
    if not any(line.startswith("root:x:0:") for line in passwd):
        yield "root account"
    for line in passwd:
        name, pw, uid, *_ = line.split(":")
        if name == "alarm" or pw != "x" or (uid == "0" and name != "root") or 1000 <= int(uid) < 60000:
            yield "unexpected user in passwd"
    shadow = (root / "etc/shadow").read_text().splitlines()
    if not any(line.startswith("root:") for line in shadow):
        yield "missing root in shadow"
    for line in shadow:
        if not re.fullmatch(r"[!*]+", line.split(":")[1]):
            yield "non-locked credential in shadow"
    for p in (root / "etc/skel/.config").rglob("*"):
        if p.is_file() and not p.is_symlink() and p.stat().st_size <= 2**20 and PERSONAL.search(p.read_bytes()):
            yield f"check personal template data: {p.relative_to(root)}"
    for subtree in ("etc", "root", "usr/local", "var/lib/tb522fu"):
        for p in (root / subtree).rglob("*"):
            if p.is_symlink() or not p.is_file():
                continue
            if p.stat().st_size <= 2**20 and SECRET.search(p.read_bytes()):
                yield f"check sensitive content: {p.relative_to(root)}"


if __name__ == "__main__":
    errors = sorted(set(check(Path(sys.argv[1]))))
    if errors:
        sys.exit("rootfs check failed:\n" + "\n".join(errors))
    print("rootfs: account, host identity, key and boot prerequisite checks passed")
