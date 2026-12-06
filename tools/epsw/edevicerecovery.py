#!/usr/bin/env python3

import argparse
import hashlib
import os
import plistlib
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path
import ctypes

BOOT = {
    'eBSS': 'ebss',
    'eBEC': 'ebec',
    'RestoreLogo':
    'logo', 'RestoreRamDisk':
    'rdsk', 'RestoreKernelCache': 'rkrn'
}

FIRMWARE = {
    'LLB': 'illb',
    'eBoot': 'ebot',
    'BootLogo': 'logo',
    'KernelCache': 'krnl'
}

INSTALL = dict(FIRMWARE, System='syst')
BMAN = 'RestoreBootManifest'
FW_LIMIT = 32 * 1024**2
FW_TOTAL_LIMIT = 48 * 1024**2
HEADER = struct.Struct('<IIBBHI')
SYSTEM_BYTES = 2 * 1024**3
VERBOSE = False

def progress(label, done, total):
    pct = 100 * done / total
    filled = 50 * done // total
    print(f'\r[{"=" * filled}{" " * (50-filled)}] {pct:5.1f}% ',
          end='\n' if done == total else '', flush=True)

def trace(msg):
    if VERBOSE: log(msg)

def log(msg):
    print(msg, flush=True)

def _print_verify_progress(done, total):
    pct = min(100.0, (done * 100.0 / total) if total else 100.0)
    filled = int(pct // 2)
    bar = '=' * filled + ' ' * (50 - filled)
    sys.stdout.write(f'\rVerifying [{bar}] {pct:5.1f}% ')
    sys.stdout.flush()

def check_archive(z, stage, verify=True, erase=False):
    names = z.namelist()

    if len(set(names)) != len(names):
        raise ValueError('duplicate ZIP entries')

    info = z.getinfo('BuildManifest.plist')

    if info.file_size > 1024 * 1024:
        raise ValueError('manifest too large')

    m = plistlib.loads(z.read(info))

    if m['ManifestVersion'] != 1 or 'EMEX64,1' not in m['SupportedProductTypes']:
        raise ValueError('unsupported EPSW')

    entries = m['Manifest']
    boot_entries = dict(BOOT)

    if BMAN in entries or erase:
        boot_entries[BMAN] = 'bman'

    for key, kind in boot_entries.items():
        if entries[key]['Type'] != kind or entries[key]['ManifestGroup'] != 'Restore':
            raise ValueError('incorrect restore component: ' + key)

    if erase:
        if m.get('OperatingSystem') != 'linux' or not m.get('SystemImageIncluded'):
            raise ValueError('erase preparation requires a complete Linux EPSW')

        for key, kind in INSTALL.items():
            if entries[key]['Type'] != kind or entries[key]['ManifestGroup'] != 'Boot':
                raise ValueError('incorrect installed component: ' + key)

    if erase and sum(entries[k]['Size'] for k in FIRMWARE) > FW_TOTAL_LIMIT:
        raise ValueError('firmware group exceeds staging limit')

    target_keys = entries if (verify or erase) else boot_entries
    zip_infos = {}

    for key in target_keys:
        e = entries[key]

        if key in boot_entries and not 0 < e['Size'] <= (
            1024 * 1024 if key == BMAN else 512 * 1024 * 1024
        ):
            raise ValueError('invalid recovery component size: ' + key)

        if key in FIRMWARE and erase and not 0 < e['Size'] <= FW_LIMIT:
            raise ValueError('invalid firmware component size: ' + key)

        zi = z.getinfo(e['Path'])

        if zi.file_size != e['Size'] or not zi.file_size:
            raise ValueError('size mismatch: ' + key)

        zip_infos[key] = zi

    if verify:
        arc_name = os.path.basename(z.filename) if z.filename else 'EPSW'
        total_bytes = sum(entries[k]['Size'] for k in entries)
        verified_bytes = 0

        log(f"Verifying '{arc_name}'...")
        _print_verify_progress(0, total_bytes)

        for key, e in entries.items():
            h = hashlib.sha256()

            with z.open(zip_infos[key]) as f:
                while chunk := f.read(1024 * 1024):
                    h.update(chunk)
                    verified_bytes += len(chunk)
                    _print_verify_progress(verified_bytes, total_bytes)

            if h.digest() != e['SHA256']:
                sys.stdout.write('\n')
                sys.stdout.flush()
                raise ValueError('checksum mismatch: ' + key)

        _print_verify_progress(total_bytes, total_bytes)
        sys.stdout.write('\n')
        sys.stdout.flush()
        log('Checksum matches.')

    log('Extracting BuildManifest from EPSW')
    log(f"EPSW Product Version: {m['ProductVersion']}")
    log(f"EPSW Product Build: {m['ProductBuildVersion']}")

    return m

def extract_component(z, manifest, stage, key):
    e = manifest['Manifest'][key]
    zi = z.getinfo(e['Path'])

    if zi.file_size != e['Size'] or not zi.file_size:
        raise ValueError('size mismatch: ' + key)

    dest = stage / (key + '.img4')

    log(f"Extracting {Path(e['Path']).name} ({e['Path']})...")

    h = hashlib.sha256()

    try:
        with z.open(zi) as src, dest.open('wb') as out:
            while chunk := src.read(1024 * 1024):
                h.update(chunk)
                out.write(chunk)

        if h.digest() != e['SHA256']:
            raise ValueError('checksum mismatch: ' + key)

    except Exception:
        dest.unlink(missing_ok=True)
        raise

    return dest

def boot(irecv, stage, timeout, boot_args, z, manifest):
    def run(*args, check=True):
        return subprocess.run([str(irecv), *map(str, args)], check=check, timeout=timeout, stdout=None if check else subprocess.DEVNULL, stderr=None if check else subprocess.DEVNULL)
    def wait():
        end = time.monotonic() + timeout

        while time.monotonic() < end:
            try:
                result = subprocess.run(
                    [str(irecv), '-q'],
                    capture_output=True,
                    text=True,
                    timeout=5
                )

                if result.returncode == 0:
                    return dict(
                        line.split(':', 1)
                        for line in result.stdout.splitlines()
                        if ':' in line
                    )

            except subprocess.TimeoutExpired:
                pass

            time.sleep(.5)

        raise TimeoutError('iRecovery device not ready')
    def sending(key):
        path = extract_component(z, manifest, stage, key)
        log(f'Sending {key} ({path.stat().st_size} bytes)...')
        run('-f', path)
    def getenv(name):
        result = subprocess.run(
            [str(irecv), '-s'],
            input=f'getenv {name}\n/exit\n',
            capture_output=True,
            text=True,
            timeout=timeout
        )

        trace(
            f"getenv {name}: rc={result.returncode} "
            f"out={result.stdout!r} err={result.stderr!r}"
        )

        if result.returncode != 0:
            return '(unknown)'

        for line in result.stdout.splitlines():
            line = line.strip().lstrip('>').strip()

            if not line:
                continue

            if line.startswith(('getenv ', '/exit')):
                continue

            return line

        return '(unknown)'

    # from SecureROM to Recovery Mode
    info = wait()
    log('Found device in DFU mode')
    ecid = int(info['ECID'].strip(), 16)
    log(f'ECID: {ecid}')

    for key in ('eBSS', 'eBEC'):
        wait()
        sending(key)

    log('Waiting for device to enter recovery mode...')
    wait()
    log('Recovery Mode Environment:')
    log(f"eBoot build-version={getenv('build-version')}")
    log(f"eBoot build-style={getenv('build-style')}")

    # from Recovery Mode to Restore Mode
    if BMAN in manifest['Manifest']:
        sending(BMAN)
        run('-c', 'boot-manifest')

    for key, command in (('RestoreLogo', 'setpicture 0'),
                         ('RestoreRamDisk', 'ramdisk'),
                         ('RestoreKernelCache', None)):
        sending(key)
        if command:
            run('-c', command)

    run('-c', 'boot-args ' + boot_args)
    log('Booting restore kernelcache...')
    run('-c', 'bootx')


class WrongDeviceError(ConnectionError):
    pass

class Wire:
    def __init__(self, conn, timeout, deadline=None):
        self.conn = conn; self.timeout = timeout; self.seq = 1
        self.deadline = deadline
    def remaining(self):
        left = self.timeout if self.deadline is None else min(self.timeout, self.deadline - time.monotonic())
        if left <= 0: raise TimeoutError('Shira USB connection timeout')
        return left
    def read(self, n, deadline):
        data = bytearray()
        while len(data) < n:
            left = deadline - time.monotonic()
            if left <= 0: raise TimeoutError('USB response timeout')
            self.conn.settimeout(left)
            b = self.conn.recv(n - len(data))
            if not b:
                raise ConnectionError('Device disconnected')
            data.extend(b)
        return bytes(data)
    def frame(self, deadline):
        t, seq, ep, status, flags, size = HEADER.unpack(self.read(HEADER.size, deadline))
        if size > (1024 * 1024): raise ValueError('oversized UDC frame')
        return t, seq, ep, status, self.read(size, deadline)
    def send(self, t, ep=0, data=b''):
        seq = self.seq; self.seq += 1
        self.conn.settimeout(self.remaining())
        self.conn.sendall(HEADER.pack(t, seq, ep, 0, 0, len(data)) + data)
        return seq
    def rpc(self, t, ep=0, data=b''):
        seq = self.send(t, ep, data)
        end = time.monotonic() + self.remaining()
        while True:
            typ, s, endpoint, status, payload = self.frame(end)
            if typ == 2:
                raise ConnectionError('USB detached')
            if typ != 7 or s != seq:
                continue
            if status:
                raise OSError(f'USB transfer status {status}, endpoint {ep:#04x}')
            return payload
    def setup(self, request_type, request, value, index=0, length=0):
        return self.rpc(4, data=struct.pack('<BBHHH', request_type, request, value, index, length))
    def enumerate(self):
        self.send(3)
        time.sleep(.1)
        d = self.setup(0x80, 6, 0x100, length=18)
        if len(d) != 18 or d[:2] != b'\x12\x01': raise ValueError('invalid device descriptor')
        vid, pid = struct.unpack_from('<HH', d, 8)
        if (vid, pid) != (0xe640, 4): raise WrongDeviceError(f'not Shira Restore: {vid:04x}:{pid:04x}')
        self.setup(0, 5, 1)
        c = self.setup(0x80, 6, 0x200, length=9)
        if len(c) != 9 or c[1] != 2: raise ValueError('invalid configuration header')
        size = struct.unpack_from('<H', c, 2)[0]
        if not 9 <= size <= 4096: raise ValueError('invalid configuration length')
        c = self.setup(0x80, 6, 0x200, length=size)
        if len(c) != size: raise ValueError('short configuration descriptor')
        pos = 0; endpoints = set(); active = False
        while pos < len(c):
            n = c[pos]
            if n < 2 or pos+n > len(c): raise ValueError('malformed USB descriptor')
            desc = c[pos:pos+n]
            if desc[1] == 4:
                active = n >= 9 and desc[3] == 0 and desc[5:8] == bytes((255, 0x52, 1))
            elif desc[1] == 5 and active and n >= 7 and desc[3] & 3 == 2:
                endpoints.add(desc[2])
            pos += n
        if endpoints != {1, 0x82}: raise ValueError(f'unexpected restore endpoints: {endpoints}')
        self.setup(0, 9, c[5]); log('Found device in Restore mode')
        trace('USB configured (E640:0004)')
    def command(self, cmd):
        self.rpc(5, 1, (cmd+'\n').encode('ascii'))
        return self.response(cmd)
    def response(self, cmd, system_bytes=None):
        if cmd == 'VerifySystem' and (system_bytes is None or not 0 < system_bytes <= SYSTEM_BYTES):
            raise ValueError('invalid expected System size')
        pending = bytearray()
        verified = 0
        while True:
            chunk = self.rpc(6, 0x82)
            if not chunk: raise ValueError('empty USB response')
            pending.extend(chunk)
            if len(pending) > 4096: raise ValueError('oversized response')
            while b'\n' in pending:
                line, _, rest = pending.partition(b'\n')
                pending = bytearray(rest)
                answer = line.decode('utf-8').rstrip('\r')
                if answer.startswith('Log '):
                    if answer[4:] == 'Verifying filesystem':
                        if cmd != 'VerifySystem':
                            raise ValueError('unexpected filesystem verification log')
                        log('Verifying filesystem')
                        progress('Verifying filesystem', 0, system_bytes)
                    else:
                        log({'Partitioning NAND': 'Creating partition map',
                             'Formatting Firmware and Data': 'Creating filesystems (Firmware and Data)',
                             'Installing KernelCache': 'Installing kernelcache'}.get(answer[4:], answer[4:]))
                    continue
                if answer.startswith('Progress VerifySystem '):
                    if cmd != 'VerifySystem':
                        raise ValueError('unexpected verification progress')
                    _, _, done, total = answer.split()
                    done, total = int(done), int(total)
                    if total != system_bytes or not 0 <= done <= total or done < verified:
                        raise ValueError('invalid filesystem verification progress')
                    verified = done
                    progress('Verifying filesystem', done, total)
                    continue
                trace(cmd + ': ' + answer)
                if not answer.startswith('OK '):
                    raise ValueError('recoveryd rejected command: ' + answer)
                if cmd == 'VerifySystem' and verified != system_bytes:
                    raise ValueError('missing final verification progress')
                if pending:
                    raise ValueError('unexpected data after terminal response')
                return answer


def send_firmware(wire, stage, key, z, manifest):
    path = extract_component(z, manifest, stage, key)
    size = path.stat().st_size
    if wire.command(f'SendPayload {key} {size}') != 'OK Ready':
        raise ValueError('device not ready for ' + key)
    log(f'Sending {key} ({size} bytes)...')
    with path.open('rb') as f:
        sent = 0
        for chunk in iter(lambda: f.read(32768), b''):
            wire.rpc(5, 1, chunk)
            sent += len(chunk)
    if sent != size:
        raise ValueError('firmware file changed during transfer')
    if wire.response('Verify ' + key) != 'OK Verified ' + key:
        raise ValueError('unexpected firmware verification result')
    log('Done sending ' + key)


def system_parts(path):
    size = path.stat().st_size
    with path.open('rb') as f:
        def hdr(tag):
            b = f.read(2)
            if len(b) != 2 or b[0] != tag: raise ValueError('invalid System IMG4 header')
            n = b[1]
            if n < 128: return n
            count = n & 127
            if not 1 <= count <= 8: raise ValueError('invalid DER length')
            b = f.read(count)
            if len(b) != count or not b[0]: raise ValueError('invalid DER length')
            n = int.from_bytes(b, 'big')
            if n < 128: raise ValueError('noncanonical DER length')
            return n
        def label(expected=None):
            n = hdr(0x16)
            if n > 65536 or f.tell()+n > 65536: raise ValueError('oversized System header')
            b = f.read(n)
            if len(b) != n or (expected is not None and b != expected): raise ValueError('wrong System IMG4 label')
        n = hdr(0x30)
        if f.tell()+n != size: raise ValueError('wrong outer IMG4 length')
        label(b'IMG4')
        n = hdr(0x30); end = f.tell()+n
        label(b'IM4P'); label(b'syst'); label()
        raw = hdr(4); pn = f.tell()
        if not 0 < raw <= SYSTEM_BYTES or raw % 4096 or pn+raw != end or not 0 < size-end <= 65536:
            raise ValueError('Invalid raw System ext4 payload')
        f.seek(0); prefix = f.read(pn); f.seek(end); tail = f.read()
        return prefix, tail, raw

def send_system(wire, path):
    prefix, tail, raw = system_parts(path)
    log('About to send filesystem...')
    log('Validating the filesystem')
    if wire.command(f'SendSystem {len(prefix)} {len(tail)} {raw}') != 'OK ReadyMetadata':
        raise ValueError('device not ready for System metadata')
    for data in (prefix, tail):
        for off in range(0, len(data), 32768): wire.rpc(5, 1, data[off:off+32768])
    if wire.response('System metadata') != 'OK ReadyFilesystem':
        raise ValueError('device rejected System metadata')
    log('Filesystem authorization validated')
    log('Sending filesystem now...')
    progress('Sending filesystem', 0, raw)
    with path.open('rb') as f:
        f.seek(len(prefix)); sent = 0
        while sent < raw:
            chunk = f.read(min(1024 * 1024, raw-sent))
            if not chunk: raise ValueError('short System payload')
            wire.rpc(5, 1, chunk); sent += len(chunk)
            if sent == raw or sent % (4*1024**2) == 0: progress('Sending filesystem', sent, raw)
    log('Done sending filesystem')
    if wire.response('VerifySystem', system_bytes=raw) != 'OK SystemVerified':
        raise ValueError('unexpected System verification result')
    log('Filesystem verified')


def prepare_erase(wire, info, status, stage, reboot=False, z=None, manifest=None):
    if status != 'OK Idle':
        raise ValueError('restore requires an idle recoveryd')

    fields = dict(item.split('=', 1) for item in info[3:].split() if '=' in item)
    if fields.get('Protocol') != '2' or int(fields.get('NANDBytes', '0')) < 2306867200:
        raise ValueError('unsupported protocol or insufficient NAND capacity')

    # the device must already possess its trust anchors from eBEC
    wire.command('GetManifestDigests')
    system_path = extract_component(z, manifest, stage, 'System')
    system_parts(system_path)

    log('About to restore device...')
    log('Authenticating firmware...')
    for key in FIRMWARE:
        send_firmware(wire, stage, key, z, manifest)
    log('WARNING: This restore will erase all device data.')
    for cmd, expected in [('StartRestore ERASE', 'Authorized'),
                          ('PartitionNAND', 'Partitioned'),
                          ('FormatNAND', 'Formatted'),
                          ('MountFirmware', 'Mounted'),
                          ('InstallFirmware', 'FirmwareStaged')]:
        if cmd == 'MountFirmware':
            log('Mounting filesystems')
        elif cmd == 'InstallFirmware':
            log('Flashing firmware')
        if wire.command(cmd) != 'OK ' + expected:
            raise ValueError('unexpected restore state after ' + cmd)
    if wire.command('GetStatus') != 'OK FirmwareStaged':
        raise ValueError('unexpected final firmware state')
    send_system(wire, stage / 'System.img4')
    log('Finalizing restore...')
    if wire.command('FinishRestore') != 'OK Complete' or wire.command('GetStatus') != 'OK Complete':
        raise ValueError('restore commit not confirmed')
    log('Status: Restore Finished')
    if reboot:
        log('Rebooting device')
        if wire.command('Reboot') != 'OK Rebooting': raise ValueError('reboot not acknowledged')
    else: log('Device ready to reboot.')
    log('DONE')

def probe(path, timeout, erase=False, stage=None, reboot=False, z=None, manifest=None):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
        server.bind(str(path))
        try:
            server.listen(1)
            log('Waiting for device to enter restore mode...')
            end = time.monotonic() + timeout
            last_error = None
            while time.monotonic() < end:
                server.settimeout(max(0.001, end - time.monotonic()))
                try:
                    conn, _ = server.accept()
                except TimeoutError:
                    break
                with conn:
                    wire = Wire(conn, min(timeout, 5), deadline=end)
                    try:
                        while True:
                            t, _, _, _, _ = wire.frame(end)
                            if t == 1:
                                break
                        wire.enumerate()
                    except (ConnectionError, TimeoutError) as exc:
                        last_error = exc
                        trace(f'{exc}; waiting for device to reconnect in restore mode...')
                    else:
                        wire.timeout = timeout
                        wire.deadline = None
                        info = wire.command('GetDeviceInfo')
                        status = wire.command('GetStatus')
                        if erase:
                            prepare_erase(wire, info, status, stage, reboot, z, manifest)
                        return
                time.sleep(min(0.5, max(0, end - time.monotonic())))
            raise TimeoutError(f'Shira USB connection timeout (last error: {last_error or "no attach"})')
        finally:
            path.unlink(missing_ok=True)

def confirm_erase():
    log('This restore will erase all device data.')
    log('##################################[ WARNING ]#################################')
    log('# You are about to perform an *ERASE* restore. ALL DATA on the target device #')
    log('# will be IRREVERSIBLY DESTROYED. If you want to update your device without  #')
    log('# erasing the user data, cancel now and restart without -e or --erase        #')
    log('# command line switch.                                                       #')
    log('# Type YES and press ENTER to continue, or hit CTRL+C to cancel.             #')
    log('##############################################################################')
    try:
        answer = input('> ')
    except EOFError:
        answer = ''
    if answer.strip() != 'YES':
        raise ValueError('erase restore cancelled by user')

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('epsw', type=Path)
    p.add_argument('--irecovery', type=Path, default=Path(__file__).resolve().parents[2]/'Build/irecovery/bin/irecovery' if Path(__file__).resolve().parent.name == 'edevicerecovery' else Path('Build/irecovery/bin/irecovery'))
    p.add_argument('--socket', type=Path, default=Path(os.environ.get('EMEX64_UDC_SOCK', '/tmp/emex64-udc.sock')))
    p.add_argument('--timeout', type=float, default=120)
    p.add_argument('--boot-args', default='quiet loglevel=0 restore-ui')
    mode = p.add_mutually_exclusive_group()
    mode.add_argument('--already-booted', action='store_true')
    mode.add_argument('--verify-only', action='store_true')
    p.add_argument('--erase', action='store_true', help='erase and restore the entire NAND')
    p.add_argument('--reboot', action='store_true', help='request reboot after successful restore')
    p.add_argument('--no-verify', action='store_true', help='skip full EPSW checksum verification')
    p.add_argument('--verbose', action='store_true', help='show protocol diagnostics')

    global VERBOSE

    a = p.parse_args()
    VERBOSE = a.verbose

    if a.reboot and not a.erase:
        p.error('--reboot requires --erase')
    if a.erase and a.verify_only:
        p.error('--erase cannot be combined with --verify-only')
    if a.timeout <= 0:
        p.error('timeout must be positive')

    os.environ['EMEX64_UDC_SOCK'] = str(a.socket)
    with tempfile.TemporaryDirectory(prefix='epsw-') as tmp, zipfile.ZipFile(a.epsw) as z:
        stage = Path(tmp)
        manifest = check_archive(z, stage, verify=not a.no_verify, erase=a.erase)
        # not yet (very annoying that early on)
        # confirm_erase()
        if a.verify_only:
            log('DONE')
            return
        if not a.already_booted:
            boot(a.irecovery.resolve(), stage, a.timeout, a.boot_args, z, manifest)
        probe(a.socket, a.timeout, a.erase, stage, a.reboot, z, manifest)
    if not a.erase: log('Recovery connection verified; no NAND changes requested')

if __name__ == '__main__':
    try: sys.exit(main())
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile, subprocess.SubprocessError, plistlib.InvalidFileException) as e:
        print(f'ERROR: {e}', file=sys.stderr); sys.exit(1)
