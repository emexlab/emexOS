#!/usr/bin/env python3

import hashlib
import io
import os
import sys
import tarfile
import time

SCRIPTS = ("preinst", "postinst", "prerm", "postrm", "config")


def entries(root, skip_debian):
    """(archive name, path) for everything under root, sorted, parents first"""
    out = []
    for dirpath, dirnames, filenames in os.walk(root):
        rel = os.path.relpath(dirpath, root)
        if skip_debian and (rel == "DEBIAN" or rel.startswith("DEBIAN" + os.sep)):
            dirnames[:] = []
            continue
        dirnames.sort()
        if rel != ".":
            out.append(("./" + rel.replace(os.sep, "/"), dirpath))
        for name in sorted(filenames + [d for d in dirnames if os.path.islink(os.path.join(dirpath, d))]):
            if rel == "." and name == "DEBIAN" and skip_debian:
                continue
            path = os.path.join(dirpath, name)
            arc = "./" + (name if rel == "." else rel.replace(os.sep, "/") + "/" + name)
            out.append((arc, path))
    return out


def add(tar, arc, path, mtime, mode=None):
    info = tar.gettarinfo(path, arcname=arc)
    info.uid = info.gid = 0
    info.uname = info.gname = "root"
    if not info.isreg():
        info.mtime = mtime
    special = os.lstat(path).st_mode & 0o7000
    if info.isdir():
        info.mode = 0o755 | special
    elif info.isreg():
        info.mode = (mode if mode is not None else (0o755 if os.stat(path).st_mode & 0o111 else 0o644)) | special
        if arc in ("./etc/sudoers",) or arc.startswith("./etc/sudoers.d/"):
            info.mode = 0o440
    if info.isreg():
        with open(path, "rb") as f:
            tar.addfile(info, f)
    else:
        tar.addfile(info)


def tar_xz(members, mtime, root_dir=True):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:xz", format=tarfile.GNU_FORMAT) as tar:
        if root_dir:
            info = tarfile.TarInfo("./")
            info.type = tarfile.DIRTYPE
            info.mode = 0o755
            info.mtime = mtime
            info.uname = info.gname = "root"
            tar.addfile(info)
        for item in members:
            item(tar)
    return buf.getvalue()


def ar_member(name, data, mtime):
    header = "%-16s%-12d%-6d%-6d%-8s%-10d`\n" % (name, mtime, 0, 0, "100644", len(data))
    return header.encode() + data + (b"\n" if len(data) % 2 else b"")


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: mkdeb.py ROOT OUT.deb")
    root, out = sys.argv[1], sys.argv[2]
    mtime = int(os.environ.get("SOURCE_DATE_EPOCH", time.time()))
    debian = os.path.join(root, "DEBIAN")

    data_entries = entries(root, skip_debian=True)
    md5sums = []
    size = 0
    for arc, path in data_entries:
        if os.path.isfile(path) and not os.path.islink(path):
            with open(path, "rb") as f:
                md5sums.append("%s  %s\n" % (hashlib.md5(f.read()).hexdigest(), arc[2:]))
            size += os.path.getsize(path)
    size_kib = (size + 1023) // 1024

    with open(os.path.join(debian, "control")) as f:
        control = f.read()
    if not control.endswith("\n"):
        control += "\n"
    if "\nInstalled-Size:" not in "\n" + control:
        lines = control.splitlines(True)
        at = next((i + 1 for i, l in enumerate(lines) if l.startswith("Architecture:")), len(lines))
        lines.insert(at, "Installed-Size: %d\n" % size_kib)
        control = "".join(lines)

    def control_member(name, data, mode):
        def put(tar):
            info = tarfile.TarInfo("./" + name)
            info.size = len(data)
            info.mode = mode
            info.mtime = mtime
            info.uname = info.gname = "root"
            tar.addfile(info, io.BytesIO(data))
        return put

    members = [control_member("control", control.encode(), 0o644)]
    if md5sums:
        members.append(control_member("md5sums", "".join(md5sums).encode(), 0o644))
    if not os.path.isfile(os.path.join(debian, "conffiles")):
        conffiles = ["/" + arc[2:] + "\n" for arc, path in data_entries
                     if arc.startswith("./etc/") and os.path.isfile(path) and not os.path.islink(path)]
        if conffiles:
            members.append(control_member("conffiles", "".join(conffiles).encode(), 0o644))
    for name in sorted(os.listdir(debian)):
        if name in ("control", "md5sums"):
            continue
        with open(os.path.join(debian, name), "rb") as f:
            members.append(control_member(name, f.read(), 0o755 if name in SCRIPTS else 0o644))
    control_tar = tar_xz(members, mtime)

    data_tar = tar_xz([lambda tar, a=a, p=p: add(tar, a, p, mtime) for a, p in data_entries], mtime)

    with open(out + ".tmp", "wb") as f:
        f.write(b"!<arch>\n")
        f.write(ar_member("debian-binary", b"2.0\n", mtime))
        f.write(ar_member("control.tar.xz", control_tar, mtime))
        f.write(ar_member("data.tar.xz", data_tar, mtime))
    os.replace(out + ".tmp", out)


main()
