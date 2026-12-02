#!/usr/bin/env python3

import filecmp
import os
import shutil
import stat
import sys

def main():
    stage, root, listfile = sys.argv[1:4]
    real_root = os.path.realpath(root)
    paths = []
    for dirpath, dirnames, filenames in os.walk(stage):
        rel = os.path.relpath(dirpath, stage)
        dest_dir = root if rel == "." else os.path.join(root, rel)
        os.makedirs(dest_dir, exist_ok=True)
        real_dir = os.path.realpath(dest_dir)
        links = [d for d in dirnames if os.path.islink(os.path.join(dirpath, d))]
        for n in filenames + links:
            src = os.path.join(dirpath, n)
            dst = os.path.join(dest_dir, n)
            if os.path.isdir(dst) and not os.path.islink(dst):
                continue
            if os.path.islink(src):
                if os.path.lexists(dst):
                    os.remove(dst)
                os.symlink(os.readlink(src), dst)
            elif os.path.isfile(src):
                if (os.path.isfile(dst) and not os.path.islink(dst)
                        and filecmp.cmp(src, dst, shallow=False)):
                    mode = stat.S_IMODE(os.stat(src).st_mode)
                    if stat.S_IMODE(os.stat(dst).st_mode) != mode:
                        os.chmod(dst, mode)
                else:
                    if os.path.lexists(dst):
                        os.remove(dst)
                    shutil.copy2(src, dst)
            else:
                continue
            paths.append(os.path.relpath(os.path.join(real_dir, n), real_root))
    os.makedirs(os.path.dirname(listfile), exist_ok=True)
    with open(listfile + ".new", "w", encoding="utf-8") as f:
        for p in sorted(set(paths)):
            f.write(p + "\n")
    os.replace(listfile + ".new", listfile)


if __name__ == "__main__":
    main()
