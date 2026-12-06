#!/usr/bin/env python3

import argparse
import hashlib
import os
import plistlib
import re
import sys
import tempfile
import zipfile
from pathlib import Path

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[2] if Path(__file__).resolve().parent.name == 'epsw' else Path.cwd())
    p.add_argument('--product', default='emexOS')
    p.add_argument('--version', default='1.0.0')
    p.add_argument('--build', default='1A1')
    p.add_argument('--device', default='EMEX64,1')
    p.add_argument('--os', choices=['linux', 'snu'], default='linux', help='Select matching boot signing group')
    p.add_argument('--system', type=Path, help='Override signed Linux System.img4 payload (same boot manifest required)')
    p.add_argument('-o', '--output', type=Path)
    a = p.parse_args()
    root = a.root.resolve()
    fw = root / 'eBoot/Build/img4'
    rec = root / 'linux/Build/img4'
    if a.os == 'linux':
        fw = rec / 'boot'
        kernel = fw / 'kernelcache.img4'
        system = a.system or fw / 'System.img4'
    else:
        if a.system:
            p.error('--system is only supported for Linux')
        kernel = root / 'Build/kernelcache.img4'
        system = None
    product_filename = a.product.replace(' ', '_')

    for value in (product_filename, a.version, a.build):
        if not re.fullmatch(r'[A-Za-z0-9._-]+', value):
            p.error('product, version and build must be filename-safe')

    out = a.output or root / 'Build' / f'{product_filename}_{a.version}_{a.build}_Restore.epsw'
    components = [
        ('eBSS', rec/'ebss.img4', 'Firmware/dfu/eBSS.img4', 'ebss', 'Restore'),
        ('eBEC', rec/'ebec.img4', 'Firmware/dfu/eBEC.img4', 'ebec', 'Restore'),
        ('LLB', fw/'llb.img4', 'Firmware/all_flash/llb.img4', 'illb', 'Boot'),
        ('eBoot', fw/'eboot.img4', 'Firmware/all_flash/eboot.img4', 'ebot', 'Boot'),
        ('BootLogo', fw/'emexlogo.img4', 'Firmware/all_flash/emexlogo.img4', 'logo', 'Boot'),
        ('RestoreLogo', rec/'emexlogo.img4', 'Restore/emexlogo.img4', 'logo', 'Restore'),
        ('RestoreRamDisk', rec/'ramdisk.img4', 'Restore/ramdisk.img4', 'rdsk', 'Restore'),
        ('RestoreKernelCache', rec/'linux.img4', 'Restore/linux.img4', 'rkrn', 'Restore'),
        ('KernelCache', kernel, 'kernelcache.img4', 'krnl', 'Boot'),
    ]
    if a.os == 'linux':
        components.append(('RestoreBootManifest', rec/'boot-manifest.img4', 'Restore/boot-manifest.img4', 'bman', 'Restore'))
    if system:
        components.append(('System', system, 'System.img4', 'syst', 'Boot'))
    missing = [str(src) for _, src, _, _, _ in components if not src.is_file() or src.stat().st_size == 0]
    if missing:
        p.error('missing or empty build artifacts:\n  ' + '\n  '.join(missing))
    ecid = int((root/'eBoot/Build/ecid').read_text().strip(), 0)
    if not 0 <= ecid < 2**64:
        p.error('invalid ECID')
    metadata = dict(ManifestVersion=1, ProductName=a.product, ProductVersion=a.version,
                    ProductBuildVersion=a.build, SupportedProductTypes=[a.device],
                    ECID=f'{ecid:016X}', SystemImageIncluded=bool(system), OperatingSystem=a.os)
    manifest = dict(metadata, Manifest={})
    restore = dict(metadata, PartitionTable='GPT', Partitions=[
        dict(Name='Firmware', Size=64*1024**2, Filesystem='ext4'),
        dict(Name='System', Size=2*1024**3, Filesystem='ext4'),
        dict(Name='Data', Size=0, Filesystem='ext4')])
    out = out.resolve()
    if any(out == src.resolve() for _, src, _, _, _ in components):
        p.error('output would overwrite an input')
    out.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix='.epsw-', dir=out.parent)
    os.close(fd)
    try:
        with zipfile.ZipFile(name, 'w', compression=zipfile.ZIP_STORED, allowZip64=True) as z:
            for key, src, dest, kind, group in components:
                h = hashlib.sha256()
                size = 0
                with src.open('rb') as f, z.open(dest, 'w', force_zip64=True) as dst:
                    while chunk := f.read(1024*1024):
                        h.update(chunk)
                        size += len(chunk)
                        dst.write(chunk)
                entry = dict(Path=dest, Size=size, SHA256=h.digest(), ManifestGroup=group)
                if kind:
                    entry['Type'] = kind
                manifest['Manifest'][key] = entry
                print(f'  {dest} ({size:,} bytes)')
            z.writestr('BuildManifest.plist', plistlib.dumps(manifest))
            z.writestr('Restore.plist', plistlib.dumps(restore))
        os.replace(name, out)
    finally:
        if os.path.exists(name):
            os.unlink(name)
    print(f'Created {out}')
    if not system:
        print('Note: no system filesystem payload included; firmware/recovery archive only.')
    print('Note: archive metadata and SHA256 checksums are not signatures; verify IMG4 authorization before use.')

if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        print(f'epsw: {exc}', file=sys.stderr)
        sys.exit(1)
