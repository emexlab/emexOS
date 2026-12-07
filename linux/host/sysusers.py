#!/usr/bin/env python3

import pathlib
import shlex
import sys

root = pathlib.Path(sys.argv[1])
etc = root / "etc"


def load(name):
    path = etc / name
    if not path.exists():
        return {}
    return {
        line.split(":")[0]: line.split(":")
        for line in path.read_text().splitlines()
        if line and not line.startswith("#")
    }


def save(name, records, mode):
    path = etc / name
    path.write_text(
        "".join(":".join(row) + "\n"
                for row in records.values())
    )
    path.chmod(mode)


users = load("passwd")
groups = load("group")
shadow = load("shadow")
gshadow = load("gshadow")

used_uids = {int(row[2]) for row in users.values()}
used_gids = {int(row[2]) for row in groups.values()}

configs = {}
entries = []
ranges = []

# higher priority configurations override vendor files
for directory in ("usr/lib/sysusers.d",
                  "usr/local/lib/sysusers.d",
                  "etc/sysusers.d"):
    for path in (root / directory).glob("*.conf"):
        configs[path.name] = path

for name, path in sorted(configs.items()):
    if path.is_symlink() and path.readlink() == pathlib.Path("/dev/null"):
        continue

    for line in path.read_text().splitlines():
        fields = shlex.split(line, comments=True)

        if not fields:
            continue

        fields += ["-"] * max(0, 6 - len(fields))
        kind, name, ident, desc, home, shell = fields

        if kind == "r":
            low, high = map(int, ident.split("-"))
            ranges.append((low, high))
        elif kind in ("u", "u!", "g", "m"):
            entries.append(fields)
        else:
            raise SystemExit(f"Unsupported sysusers entry: {line}")

if not ranges:
    ranges = [(100, 999)]


def allocate():
    for low, high in sorted(ranges, reverse=True):
        for ident in range(high, low - 1, -1):
            if ident not in used_uids and ident not in used_gids:
                return ident

    raise SystemExit("No free system UID/GID")


def add_group(name, gid=None):
    if name in groups:
        return int(groups[name][2])

    if gid is None:
        gid = allocate()

    if gid in used_gids:
        raise SystemExit(f"GID collision: {name}: {gid}")

    groups[name] = [name, "x", str(gid), ""]
    gshadow[name] = [name, "!", "", ""]
    used_gids.add(gid)

    print(f"== sysusers: group {name} ({gid})")

    return gid


# Explicit groups first.
for kind, name, ident, desc, home, shell in entries:
    if kind == "g":
        add_group(name, None if ident == "-" else int(ident))

# System users.
for kind, name, ident, desc, home, shell in entries:
    if kind not in ("u", "u!") or name in users:
        continue

    uid_spec, _, gid_spec = ident.partition(":")

    if uid_spec == "-":
        uid = int(groups[name][2]) if name in groups else allocate()
    else:
        uid = int(uid_spec)

    if uid in used_uids:
        raise SystemExit(f"UID collision: {name}: {uid}")

    if gid_spec and gid_spec != "-":
        if gid_spec.isdecimal():
            gid = int(gid_spec)
            if gid not in used_gids:
                raise SystemExit(f"Unknown GID: {gid}")
        else:
            gid = add_group(gid_spec)
    else:
        gid = add_group(name, uid)

    users[name] = [
        name,
        "x",
        str(uid),
        str(gid),
        "" if desc == "-" else desc,
        "/" if home == "-" else home,
        "/usr/bin/nologin" if shell == "-" else shell
    ]

    shadow[name] = [
        name, "!", "0", "0", "99999", "7", "", "", ""
    ]

    used_uids.add(uid)

    print(f"== sysusers: user {name} ({uid}:{gid})")

# supplementary memberships
for kind, name, group, desc, home, shell in entries:
    if kind != "m":
        continue

    if name not in users:
        raise SystemExit(f"Unknown user: {name}")

    add_group(group)

    members = set(filter(None, groups[group][3].split(",")))
    members.add(name)

    groups[group][3] = ",".join(sorted(members))

    if group not in gshadow:
        gshadow[group] = [group, "!", "", ""]

    gshadow[group][3] = groups[group][3]

save("passwd", users, 0o644)
save("group", groups, 0o644)
save("shadow", shadow, 0o600)
save("gshadow", gshadow, 0o600)

print("== system account provisioning complete")
