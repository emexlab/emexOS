#!/usr/bin/env python3
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import sys

MAX_FILE = 16 * 1024 * 1024
COMPONENTS = ("llb.im4p", "eboot.im4p", "emexlogo.im4p", "kernelcache.im4p",
              "System.im4p", "update-kernelcache.im4p", "update-ramdisk.im4p")

PROTECTED = frozenset((
    'etc/passwd', 'etc/group', 'etc/shadow', 'etc/gshadow',
    'etc/passwd-', 'etc/group-', 'etc/shadow-', 'etc/gshadow-',
    'etc/machine-id', 'etc/hostname', 'etc/hosts', 'etc/fstab',
    'etc/crypttab', 'etc/sudoers', 'etc/subuid', 'etc/subgid',
    'etc/resolv.conf', 'etc/localtime',
))
PROTECTED_PREFIXES = ('etc/ssh/', 'etc/pam.d/', 'etc/sudoers.d/',
    'etc/security/', 'etc/ssl/private/', 'etc/NetworkManager/system-connections/',
    'etc/systemd/system/')


def create(binary, defaults, policy, output, previous=None):
    binary, defaults, policy, output = map(Path, (binary, defaults, policy, output))
    if previous is None:
        previous = os.environ.get('SHIRA_PREVIOUS_ETC') or None
    if previous is not None:
        previous = Path(previous)
        if not previous.is_dir() or previous.is_symlink():
            raise ValueError(f'not a real previous defaults directory: {previous}')
    if not defaults.is_dir() or defaults.is_symlink():
        raise ValueError(f'missing staged etc: {defaults}')
    paths, seen = [], set()
    entries = {name: (stat.S_IFDIR | 0o755, b'') for name in
               ('.', 'dev', 'proc', 'sys', 'run', 'sbin', 'migration', 'migration/defaults')}
    entries['init'] = (stat.S_IFREG | 0o755, binary.read_bytes())
    if not entries['init'][1]:
        raise ValueError('empty updated binary')
    entries['sbin/updated'] = (stat.S_IFLNK | 0o777, b'../init')

    def add_default(root, prefix, parts):
        src = root
        for i, part in enumerate(parts[1:]):
            src = src / part
            st = src.lstat()
            if i < len(parts) - 2:
                if not stat.S_ISDIR(st.st_mode):
                    raise ValueError(f'not a real directory: {src}')
            elif not stat.S_ISREG(st.st_mode) or st.st_size > MAX_FILE or st.st_mode & 0o7022:
                raise ValueError(f'unsafe migration file: {src}')
        data = src.read_bytes()
        if len(data) != st.st_size:
            raise ValueError(f'input changed: {src}')
        entries.setdefault(prefix, (stat.S_IFDIR | 0o755, b''))
        for i in range(1, len(parts)):
            entries.setdefault(prefix + '/' + '/'.join(parts[:i]), (stat.S_IFDIR | 0o755, b''))
        entries[prefix + '/' + '/'.join(parts)] = (stat.S_IFREG | (st.st_mode & 0o777), data)

    for raw in policy.read_text(encoding='ascii').splitlines():
        rule = raw.strip()
        if not rule or rule.startswith('#'):
            continue
        upgrade = rule.startswith('upgrade ')
        path = rule[8:] if upgrade else rule
        parts = path.split('/')
        if (len(parts) < 2 or parts[0] != 'etc' or len(path) >= 4096 or
                any(not re.fullmatch(r'[A-Za-z0-9_.+\-]{1,255}', p) or p in ('.', '..') for p in parts)):
            raise ValueError(f'unsafe migration path: {path!r}')
        if path in PROTECTED or path.startswith(PROTECTED_PREFIXES):
            raise ValueError(f'protected configuration needs a dedicated migration: {path}')
        if path in seen or len(paths) >= 4096:
            raise ValueError(f'duplicate or excessive migration entry: {path}')
        if upgrade and previous is None:
            raise ValueError('upgrade rule requires SHIRA_PREVIOUS_ETC or an explicit previous defaults directory')
        add_default(defaults, 'migration/defaults', parts)
        if upgrade:
            add_default(previous, 'migration/previous', parts)
        seen.add(path)
        paths.append(rule)
    entries['migration/paths'] = (stat.S_IFREG | 0o644, ''.join(p + '\n' for p in paths).encode('ascii'))
    # Kernel newc format, root-owned entries irrespective of build-host uid/gid.
    with output.open('wb') as f:
        def put(name, mode, data, ino):
            name = name.encode('ascii') + b'\0'
            fields = (ino, mode, 0, 0, 2 if stat.S_ISDIR(mode) else 1, 0,
                      len(data), 0, 0, 0, 0, len(name), 0)
            f.write(b'070701' + ''.join(f'{v:08x}' for v in fields).encode('ascii'))
            f.write(name)
            f.write(b'\0' * (-(110 + len(name)) % 4))
            f.write(data)
            f.write(b'\0' * (-len(data) % 4))
        for ino, (name, (mode, data)) in enumerate(entries.items(), 1):
            put(name, mode, data, ino)
        put('TRAILER!!!', 0, b'', len(entries)+1)
    print(f'== update ramdisk: {len(paths)} allowlisted migration entries')


def identity(directory, version, build):
    directory = Path(directory)
    result = {'version': version, 'build': build, 'components': {}}
    for name in COMPONENTS:
        h = hashlib.sha256()
        with (directory / name).open('rb') as f:
            while chunk := f.read(1024 * 1024):
                h.update(chunk)
        if not (directory / name).stat().st_size:
            raise ValueError(f'empty component: {name}')
        result['components'][name] = h.hexdigest()
    return result


def main():
    command, *args = sys.argv[1:]
    if command == 'create' and len(args) in (4, 5):
        create(*args)
    elif command in ('stamp', 'check') and len(args) == 4:
        directory, version, build, stamp = args
        stamp = Path(stamp)
        current = identity(directory, version, build)
        if command == 'stamp':
            temp = stamp.with_suffix('.tmp')
            temp.write_text(json.dumps(current, sort_keys=True) + '\n')
            os.replace(temp, stamp)
        elif current != json.loads(stamp.read_text()):
            raise ValueError('OTA inputs changed; rerun --update-only')
    else:
        raise ValueError('usage: update_ramdisk.py create BINARY STAGED_ETC POLICY OUTPUT [PREVIOUS_ETC] | stamp/check IM4P_DIR VERSION BUILD STAMP')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, IndexError) as exc:
        sys.exit(f'update_ramdisk: {exc}')
