#!/usr/bin/env python3

import os
import sys

def main():
    manifests, root, name, version = sys.argv[1:5]
    st = os.stat(os.path.join(manifests, ".mark"))
    mark_ns = st.st_mtime_ns
    mark = st.st_mtime
    owners_path = os.path.join(manifests, "owners")

    mine = set()
    listed = os.path.join(manifests, "lists", name)
    if os.path.isfile(listed):
        with open(listed, encoding="utf-8") as f:
            for line in f:
                p = line.rstrip("\n")
                if p and os.path.lexists(os.path.join(root, p)):
                    mine.add(p)

    for dirpath, dirnames, filenames in os.walk(root):
        rel_dir = os.path.relpath(dirpath, root)
        rel_dir = "" if rel_dir == "." else rel_dir
        links = [d for d in dirnames if os.path.islink(os.path.join(dirpath, d))]
        for n in filenames + links:
            try:
                s = os.lstat(os.path.join(dirpath, n))
            except OSError:
                continue
            born = getattr(s, "st_birthtime", None)
            if born is None:
                new = s.st_ctime_ns > mark_ns
            else:
                new = born > mark or s.st_mtime_ns > mark_ns
            if new:
                mine.add(os.path.join(rel_dir, n) if rel_dir else n)

    out = []
    if os.path.isfile(owners_path):
        with open(owners_path, encoding="utf-8") as f:
            for line in f:
                parts = line.rstrip("\n").split("\t")
                if len(parts) < 3 or (parts[2] == root and parts[0] in mine):
                    continue
                out.append(parts[:3])
    for p in sorted(mine):
        out.append([p, name, root])
    with open(owners_path + ".new", "w", encoding="utf-8") as f:
        for parts in out:
            f.write("\t".join(parts) + "\n")
    os.replace(owners_path + ".new", owners_path)
    with open(os.path.join(manifests, name + ".version"), "w") as f:
        f.write(version + "\n")
    with open(os.path.join(manifests, name + ".root"), "w") as f:
        f.write(root + "\n")


if __name__ == "__main__":
    main()
