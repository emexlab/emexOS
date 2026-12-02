#!/usr/bin/env python3

import argparse
import filecmp
import gzip
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = ("preinst", "postinst", "prerm", "postrm")
MAINTAINER = "emexLabs <apt@emexlabs.org>"
LEFT_OUT = ("usr/share/info/", "usr/share/doc/", "usr/share/gtk-doc/",
            "usr/share/locale/")
SETUID = {"usr/bin/" + p for p in ("passwd", "su", "chsh", "chfn", "newgrp", "gpasswd", "sudo",
                                    "mount", "umount", "ping", "ping6", "traceroute")}
DEV_DIRS = ("usr/include/", "usr/lib/pkgconfig/", "usr/share/pkgconfig/", "usr/lib/cmake/",
            "usr/share/aclocal/", "usr/share/cmake/")


def left_out(path):
    if path.endswith(".la") or path.startswith(LEFT_OUT):
        return True
    if path.startswith("usr/share/i18n/charmaps/") and not path.endswith("/UTF-8.gz"):
        return True
    return False


def is_dev(path, full):
    if path.startswith(DEV_DIRS):
        return True
    if path.startswith("usr/lib/"):
        base = os.path.basename(path)
        if base.endswith(".a") or (base.endswith(".o") and "/" not in path[len("usr/lib/"):]):
            return True
        if base.endswith(".so") and os.path.islink(full) and "/" not in path[len("usr/lib/"):]:
            return True
    if path.startswith("usr/bin/") and path.endswith("-config"):
        return True
    return False


def installed_path(path):
    if path.startswith("usr/sbin/"):
        return "usr/bin/" + path[len("usr/sbin/"):]
    return path


def read_fields(path):
    """a control file's fields, in order: [(name, text with its continuation lines)]"""
    fields = []
    if not os.path.isfile(path):
        return fields
    with open(path, encoding="utf-8") as f:
        for line in f.read().splitlines():
            if not line.strip() or line.startswith("#"):
                continue
            if line[0] in " \t" and fields:
                fields[-1] = (fields[-1][0], fields[-1][1] + "\n" + line)
            elif ":" in line:
                name, text = line.split(":", 1)
                fields.append((name.strip(), text.strip()))
    return fields

ISA_SUPPORT = None

def with_isa_support(name, out):
    if not ISA_SUPPORT or name.startswith("isa-v"):
        return out
    for i, (n, t) in enumerate(out):
        if n.lower() == "pre-depends":
            if ISA_SUPPORT not in [d.strip() for d in t.split(",")]:
                out[i] = (n, t + ", " + ISA_SUPPORT)
            return out
    return out + [("Pre-Depends", ISA_SUPPORT)]

def control_text(name, version, arch, fields, defaults):
    have = {n.lower() for n, _ in fields}
    out = [("Package", name), ("Version", version), ("Architecture", arch), ("Maintainer", MAINTAINER)]
    for n, t in defaults:
        if n.lower() not in have:
            out.append((n, t))
    description = dict((n.lower(), t) for n, t in defaults).get("description")
    out = [(n, t) for n, t in out if n.lower() != "description"]
    for n, t in fields:
        if n.lower() in ("package", "version", "architecture"):
            continue
        if n.lower() == "maintainer":
            out[3] = (n, t)
        elif n.lower() == "description":
            description = t
        else:
            out.append((n, t))
    out = with_isa_support(name, out)
    out.append(("Description", description or name))
    return "".join("%s: %s\n" % (n, t.replace("${version}", version)) for n, t in out)

def is_elf(path):
    try:
        with open(path, "rb") as f:
            return f.read(4) == b"\x7fELF"
    except OSError:
        return False

def stamp_of(files, extra):
    """of what is in the files, not of when they were written: installing a
    package again does not make another .deb of it"""
    h = hashlib.sha256()
    for dest, full in files:
        st = os.lstat(full)
        h.update(("%s\0%o\n" % (dest, st.st_mode)).encode())
        if os.path.islink(full):
            h.update(os.readlink(full).encode())
        elif os.path.isfile(full):
            with open(full, "rb") as f:
                for block in iter(lambda: f.read(1 << 20), b""):
                    h.update(block)
    h.update(extra.encode())
    return h.hexdigest()


def build(name, version, arch, files, control, scripts, args):
    """files: [(path in the package, path here)]. The .deb's name, or None when it has no files."""
    if not files:
        return None
    deb = "%s_%s_%s.deb" % (name, version.replace(":", "%3a"), arch)
    out = os.path.join(args.out, deb)
    stamp_file = os.path.join(args.manifests, ".stamp-" + name)
    extra = "2" + control + "".join(open(s, encoding="utf-8").read() for s in scripts.values())
    stamp = stamp_of(files, extra)
    for old in os.listdir(args.out):
        if old.startswith(name + "_") and old.endswith("_%s.deb" % arch) and old != deb:
            os.remove(os.path.join(args.out, old))
    if os.path.isfile(out) and os.path.isfile(stamp_file) and open(stamp_file).read() == stamp:
        return deb

    stage = os.path.join(args.manifests, ".stage")
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "DEBIAN"))
    strip = []
    for dest, full in files:
        to = os.path.join(stage, dest)
        os.makedirs(os.path.dirname(to), exist_ok=True)
        if os.path.lexists(to):
            continue
        if os.path.islink(full):
            os.symlink(os.readlink(full), to)
            continue
        if os.path.isdir(full):
            os.makedirs(to, exist_ok=True)
            continue
        shutil.copy2(full, to)
        mode = os.stat(full).st_mode
        if (mode & 0o100 or ".so" in os.path.basename(dest)) and not dest.endswith((".o", ".a")) and is_elf(to):
            strip.append((to, mode & 0o7777))
    for i in range(0, len(strip), 200):
        chunk = strip[i:i + 200]
        for f, mode in chunk:
            os.chmod(f, mode | 0o200)
        subprocess.run([args.strip, "--strip-unneeded"] + [f for f, _ in chunk], stderr=subprocess.DEVNULL)
        for f, mode in chunk:
            os.chmod(f, mode)
    for dest, full in files:
        if dest in SETUID:
            os.chmod(os.path.join(stage, dest), 0o4755)
    with open(os.path.join(stage, "DEBIAN", "control"), "w", encoding="utf-8") as f:
        f.write(control)
    for script, path in scripts.items():
        shutil.copy(path, os.path.join(stage, "DEBIAN", script))
        os.chmod(os.path.join(stage, "DEBIAN", script), 0o755)
    subprocess.run([sys.executable, os.path.join(HERE, "mkdeb.py"), stage, out], check=True)
    shutil.rmtree(stage, ignore_errors=True)
    with open(stamp_file, "w") as f:
        f.write(stamp)
    print("   %s" % deb)
    return deb

MACHINE_ETC = ("passwd", "group", "shadow", "gshadow", "hostname", "hosts", "machine-id",
               "fstab", "resolv.conf", "locale.conf", "vconsole.conf")

BASE_POSTINST = """#!/bin/sh
set -e
if [ "$1" = configure ]; then
    (cd /usr/share/emex64-base/etc && find . -mindepth 1) | while read -r p; do
        p=${p#./}
        new=/usr/share/emex64-base/etc/$p
        if [ -d "$new" ] && [ ! -L "$new" ]; then
            mkdir -p "/etc/$p"
        elif [ ! -e "/etc/$p" ] && [ ! -L "/etc/$p" ]; then
            mkdir -p "$(dirname "/etc/$p")"
            cp -a "$new" "/etc/$p"
        fi
    done
    rm -rf /var/lib/emex64-base
    # before 1.13 these were not the package's files: where dpkg kept the
    # one that was there and put the package's next to it, the package's
    # is taken (the name of the system, its logo's colours, the prompt)
    if [ -n "$2" ] && dpkg --compare-versions "$2" lt 1:1.13; then
        for p in issue xdg/fastfetch/config.jsonc profile zshrc; do
            for new in "/etc/$p.dpkg-dist" "/etc/$p.dpkg-new"; do
                if [ -f "$new" ]; then mv -f "$new" "/etc/$p"; fi
            done
        done
    fi
    chmod 1777 /tmp
    chmod 700 /root
    chmod 755 /var/empty 2>/dev/null || true
    chmod 600 /etc/shadow /etc/gshadow
fi
exit 0
"""


def system_has_own(base, path, full):
    """a file of /etc that build.sh made its own for the system (sudoers, a
    service that is linked to /dev/null): the root file system has another
    one there than the package installed. It is emex64-base's, which only
    puts it where there is none, and not the package's."""
    if not base or not path.startswith("etc/"):
        return False
    there = os.path.join(base, path)
    if not os.path.lexists(there):
        return False
    if os.path.islink(there) or os.path.islink(full):
        return not (os.path.islink(there) and os.path.islink(full)
                    and os.readlink(there) == os.readlink(full))
    if not os.path.isfile(there) or not os.path.isfile(full):
        return False
    return not filecmp.cmp(there, full, shallow=False)


def build_base(args, owned):
    """emex64-base: of the root file system build.sh put together, what no
    package has: the directories, the links (/bin, /lib, ...), the services
    and what is in /etc, which goes in as /usr/share/emex64-base/etc and is
    put into /etc by the postinst where there is nothing yet"""
    taken = set()
    for name, paths in owned.items():
        taken.update(installed_path(p) for p in paths if p not in args.system_own)
    for there in args.owned:
        for dirpath, dirnames, filenames in os.walk(there):
            rel = os.path.relpath(dirpath, there)
            if rel == "DEBIAN" or rel.startswith("DEBIAN" + os.sep):
                continue
            for n in filenames + dirnames:
                if os.path.islink(os.path.join(dirpath, n)) or n in filenames:
                    taken.add(os.path.normpath(os.path.join(rel, n)))
    files = []
    for dirpath, dirnames, filenames in os.walk(args.base):
        rel = os.path.relpath(dirpath, args.base)
        rel = "" if rel == "." else rel
        if rel == "var/lib/dpkg" or rel.startswith("var/lib/dpkg/"):
            dirnames[:] = []
            continue
        links = [d for d in dirnames if os.path.islink(os.path.join(dirpath, d))]
        entries = filenames + links
        if rel and not entries and not [d for d in dirnames if d not in links]:
            entries = [None]
        for n in entries:
            path = rel if n is None else (os.path.join(rel, n) if rel else n)
            if path in taken or left_out(path):
                continue
            dest = path
            if path.startswith("etc/") and path[4:] in MACHINE_ETC:
                dest = "usr/share/emex64-base/" + path
            files.append((dest, os.path.join(args.base, path)))
    files.sort()

    depends = []
    listed = os.path.join(args.packages, "base.list")
    if os.path.isfile(listed):
        for line in open(listed, encoding="utf-8"):
            want = line.split("#")[0].strip()
            if want and want != "emex64-base":
                depends.append(want)
    version = "1:" + args.base_version
    control = control_text("emex64-base", version, args.arch, [
        ("Section", "admin"), ("Priority", "required"),
        ("Depends", ", ".join(depends)),
        ("Description", "the emex64 base system\n"
         " The system's directories and links, its name, its shells' and its\n"
         " services' set-up, and the files that are a machine's own (users and\n"
         " groups, host name, fstab), which are only put where there are none.\n"
         " And, as what it depends on, every package of the base system."),
    ], [])
    there = os.path.join(args.manifests, ".base-scripts")
    os.makedirs(there, exist_ok=True)
    with open(os.path.join(there, "postinst"), "w", encoding="utf-8") as f:
        f.write(BASE_POSTINST)
    build("emex64-base", version, args.arch, files, control,
          {"postinst": os.path.join(there, "postinst")}, args)


def deb_control(path):
    """the control file inside a .deb (an ar archive: debian-binary, control.tar.*, data.tar.*)"""
    with open(path, "rb") as f:
        if f.read(8) != b"!<arch>\n":
            return None
        while True:
            header = f.read(60)
            if len(header) < 60:
                return None
            member = header[:16].decode().strip().rstrip("/")
            size = int(header[48:58].decode().strip())
            data = f.read(size + (size & 1))[:size]
            if member.startswith("control.tar"):
                if member.endswith(".zst"):
                    return None
                with tarfile.open(fileobj=io.BytesIO(data)) as tar:
                    for m in tar.getmembers():
                        if m.name.lstrip("./") == "control":
                            return tar.extractfile(m).read().decode("utf-8")
                return None


def index(out):
    entries = []
    for deb in sorted(os.listdir(out)):
        if not deb.endswith(".deb"):
            continue
        path = os.path.join(out, deb)
        control = deb_control(path)
        if control is None:
            print("mkpackages: %s: no control file to index" % deb, file=sys.stderr)
            continue
        data = open(path, "rb").read()
        lines = control.rstrip("\n").split("\n")
        at = next((i for i, l in enumerate(lines) if l.startswith("Description:")), len(lines))
        lines[at:at] = ["Filename: ./" + deb, "Size: %d" % len(data),
                        "MD5sum: " + hashlib.md5(data).hexdigest(),
                        "SHA256: " + hashlib.sha256(data).hexdigest()]
        entries.append("\n".join(lines) + "\n")
    text = "\n".join(entries)
    with open(os.path.join(out, "Packages"), "w", encoding="utf-8") as f:
        f.write(text)
    with open(os.path.join(out, "Packages.gz"), "wb") as f:
        with gzip.GzipFile(fileobj=f, mode="wb", mtime=0) as z:
            z.write(text.encode("utf-8"))
    return [e.split("\n", 1)[0].split(":", 1)[1].strip() for e in entries]


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--manifests", required=True)
    p.add_argument("--packages", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--strip", required=True)
    p.add_argument("--arch", default="emex64e")
    p.add_argument("--only", nargs="*")
    p.add_argument("--base", help="the root file system: what no package has of it is emex64-base")
    p.add_argument("--base-version", default="1.0")
    p.add_argument("--isa-level", help="the ISA the packages were compiled for: they need isa-vN-support")
    p.add_argument("--owned", nargs="*", default=[], help="package directories (with DEBIAN) of packages made elsewhere")
    p.add_argument("--stick", nargs="*", default=[],
                   help="packages the install stick installs besides those of base.list (the kernel: its name has the release in it)")
    args = p.parse_args()
    global ISA_SUPPORT
    if args.isa_level:
        ISA_SUPPORT = "isa-v%s-support" % args.isa_level
    os.makedirs(args.out, exist_ok=True)

    owned = {}
    roots = {}
    with open(os.path.join(args.manifests, "owners"), encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) >= 3:
                owned.setdefault(parts[1], []).append(parts[0])
                roots.setdefault(parts[2], set()).add(parts[0])
    sysroot = None
    if os.path.isfile(os.path.join(args.manifests, "glibc.root")):
        sysroot = open(os.path.join(args.manifests, "glibc.root")).read().strip()
    in_sysroot = roots.get(sysroot, set())

    args.system_own = set()
    if sysroot:
        for name, paths in owned.items():
            if open(os.path.join(args.manifests, name + ".root")).read().strip() != sysroot:
                continue
            for path in paths:
                full = os.path.join(sysroot, path)
                if os.path.lexists(full) and system_has_own(args.base, path, full):
                    args.system_own.add(path)
                    print("mkpackages: /%s is not as %s installed it in the root file system: "
                          "it goes into emex64-base (it should be %s's: build.sh)" % (path, name, name),
                          file=sys.stderr)

    empty = []
    claimed = {}
    for name in sorted(owned):
        if args.only and name not in args.only:
            continue
        version = open(os.path.join(args.manifests, name + ".version")).read().strip() or "0"
        revision = os.path.join(args.packages, name, "revision")
        if os.path.isfile(revision) and open(revision).read().strip():
            version += "-" + open(revision).read().strip()
        root = open(os.path.join(args.manifests, name + ".root")).read().strip()
        main_files, dev_files = [], []
        for path in sorted(owned[name]):
            full = os.path.join(root, path)
            if not os.path.lexists(full) or left_out(path) or (root != sysroot and path in in_sysroot):
                continue
            if root == sysroot and path in args.system_own:
                continue
            dest = installed_path(path)
            if claimed.setdefault(dest, name) != name:
                print("mkpackages: %s: /%s is %s's already, left out" % (name, dest, claimed[dest]), file=sys.stderr)
                continue
            (dev_files if is_dev(path, full) else main_files).append((dest, full))
        there = os.path.join(args.packages, name)
        fields = read_fields(os.path.join(there, "control"))
        dev_fields = read_fields(os.path.join(there, "control-dev"))
        scripts = {s: os.path.join(there, s) for s in SCRIPTS if os.path.isfile(os.path.join(there, s))}
        description = dict((n.lower(), t) for n, t in fields).get("description", name).split("\n")[0]

        if os.path.isfile(os.path.join(there, "nodev")):
            main_files, dev_files = sorted(main_files + dev_files), []
            for old in os.listdir(args.out):
                if old.startswith(name + "-dev_"):
                    os.remove(os.path.join(args.out, old))
        if not main_files and dev_files and not dev_fields:
            main_files, dev_files = dev_files, []
        defaults = [("Section", "misc"), ("Priority", "optional"), ("Replaces", "emex64-base")]
        if name not in ("glibc", "linux-libc-dev") and not name.startswith("isa-v"):
            defaults.append(("Depends", "libc6"))
        if not build(name, version, args.arch, main_files,
                     control_text(name, version, args.arch, fields, defaults), scripts, args):
            empty.append(name)
        if dev_files:
            depends = "%s (= %s)" % (name, version)
            more = dict((n.lower(), t) for n, t in dev_fields).get("depends")
            dev_fields = [(n, t) for n, t in dev_fields if n.lower() != "depends"]
            dev_defaults = [("Section", "devel"), ("Priority", "optional"), ("Replaces", "emex64-base"),
                            ("Depends", depends + (", " + more if more else "")),
                            ("Description", description + " (what building programs with it needs)")]
            build(name + "-dev", version, args.arch, dev_files,
                  control_text(name + "-dev", version, args.arch, dev_fields, dev_defaults), {}, args)

    if args.base:
        build_base(args, owned)

    names = index(args.out)
    for name in empty:
        print("mkpackages: %s has no files: it was not installed in this run; build it again "
              "(remove its build directory)" % name, file=sys.stderr)
    for listed in ("base.list",):
        path = os.path.join(args.packages, listed)
        if os.path.isfile(path):
            for line in open(path, encoding="utf-8"):
                want = line.split("#")[0].strip()
                if want and want not in names:
                    print("mkpackages: %s lists %s, which is no package here" % (listed, want), file=sys.stderr)
    listed = os.path.join(args.packages, "base.list")
    if os.path.isfile(listed):
        fields = {}
        for entry in open(os.path.join(args.out, "Packages"), encoding="utf-8").read().split("\n\n"):
            one = dict(l.split(": ", 1) for l in entry.split("\n") if ": " in l and l[0] != " ")
            if "Package" in one:
                fields[one["Package"]] = one
        base = [l.split("#")[0].strip() for l in open(listed, encoding="utf-8")]
        base = [b for b in base + list(args.stick) if b in fields]
        there = set(base)
        for b in base:
            for p in fields[b].get("Provides", "").split(","):
                if p.strip():
                    there.add(p.strip().split(" ")[0])
        missing = []
        for b in base:
            for d in fields[b].get("Depends", "").split(","):
                d = d.strip().split(" ")[0]
                if d and d not in there and b != "emex64-base":
                    missing.append("%s needs %s" % (b, d))
        if missing:
            sys.exit("mkpackages: base.list is not whole, the install stick could not set these up:\n   "
                     + "\n   ".join(missing) + "\nadd what is needed to packages/base.list (or take out what needs it)")
    print("   %d packages in %s" % (len(names), args.out))


if __name__ == "__main__":
    main()
