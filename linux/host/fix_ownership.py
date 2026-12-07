#!/usr/bin/env python3

import pathlib
import subprocess
import tempfile
import sys

stage = pathlib.Path(sys.argv[1])
image = pathlib.Path(sys.argv[2])

commands = []

for path in stage.rglob("*"):
    target = "/" + path.relative_to(stage).as_posix()
    target = target.replace("\\", "\\\\").replace('"', '\\"')

    commands.append(f'set_inode_field "{target}" uid 0')
    commands.append(f'set_inode_field "{target}" gid 0')

with tempfile.NamedTemporaryFile(mode="w") as script:
    script.write("\n".join(commands) + "\n")
    script.flush()

    result = subprocess.run(
        ["debugfs", "-w", "-f", script.name, str(image)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        check=True
    )

    errors = result.stderr.splitlines()[1:]
    if errors:
        raise SystemExit("\n".join(errors))

print(f"== normalized {len(commands) // 2} filesystem entries")
