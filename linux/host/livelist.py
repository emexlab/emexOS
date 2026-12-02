#!/usr/bin/env python3

import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkpackages


def main():
    manifests, packages, sysroot, root, listfile, out = sys.argv[1:7]
    wanted = set()
    with open(listfile, encoding="utf-8") as f:
        for line in f:
            name = line.split("#")[0].strip()
            if name:
                wanted.add(name)

    known = set()
    excluded = []
    with open(os.path.join(manifests, "owners"), encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 3 or parts[2] != sysroot:
                continue
            path, name = parts[0], parts[1]
            known.add(name)
            full = os.path.join(root, path)
            if not os.path.lexists(full):
                continue
            nodev = os.path.isfile(os.path.join(packages, name, "nodev"))
            dev = not nodev and mkpackages.is_dev(path, os.path.join(sysroot, path))
            if (name + "-dev" if dev else name) not in wanted:
                excluded.append(path)

    always = {"emex64-base", "linux-image-emex64", "grub-emex64"}
    for name in sorted(wanted):
        base = name[:-4] if name.endswith("-dev") else name
        if base not in known and name not in always:
            print("installer.list: there is no package %s" % name, file=sys.stderr)

    with open(out, "w", encoding="utf-8") as f:
        for path in sorted(set(excluded)):
            f.write(path + "\n")
    print("install stick: %d packages, %d files of other packages left out" % (len(wanted), len(set(excluded))))


if __name__ == "__main__":
    main()
