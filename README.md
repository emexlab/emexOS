# ShiraOS 1.0 (SweetPotato)

## Introduction

ShiraOS is a operating system developed by emexLabs for the emex64 computer architecture. It aims to provide a secure and tightly integrated operating system comparable to macOS while retaining a familiar UNIX userspace(like macOS xD).

### Development Status

| Property         | Value       |
|------------------|-------------|
| Product          | ShiraOS     |
| Version          | 1.0.0       |
| Build Train      | SweetPotato |
| Build Generation | 1A          |
| Release Stage    | Internal    |
| Architecture     | emex64      |
| Kernel           | Linux       |
| Bootloader       | eBoot       |
| Firmware Format  | IMG4        |
| Restore Format   | EPSW        |

ShiraOS is currently under active development. Internal builds may contain incomplete features, breaking changes and stability issues.

### System Architecture

ShiraOS separates the operating system into three primary volumes:

| Volume   | Purpose                                                  |
|----------|----------------------------------------------------------|
| Firmware | Bootloaders, kernelcache and boot resources (all signed) |
| System   | Read-only, cryptographically sealed operating system     |
| Data     | User data, mutable configurations and optional software  |

Firmlinks making it able for Data paths to be reachable in the System volume.

### Package Management

ShiraOS does not ship apt or dpkg on its Signed System Volume (unlike emex64 linux from the past testing).

Instead, ShiraOS will use SPU (Shira Package Utility), a native package manager designed to install additional software into `/opt/bootstrap` without modifying the sealed operating system.

The bootstrap environment is optional and is not included in the default installation.

### Building

#### Getting Started
Before you build anything OS related, you need to run following commands:
```bash
# clones this repository and gets the latest submodules
git clone https://github.com/emexlab/ShiraOS
cd ShiraOS
git submodule update --init --recursive

# building everything that linux build script needs (also builds eBoot and EmexToolchain and so on for you)
make all
```
Also it is recommended to use macOS to build.

#### Finally my own build

Build a new official internal firmware image(--new-build increments the build number and creates a git tag):

```bash
./linux/build.sh --new-build
```

Rebuild the System Signed Volume:

```bash
./build.sh --system-only
```

Rebuild the restore ramdisk:

```bash
./build.sh --ramdisk-only
```

Package the restore archive(can be used in DFU):

```bash
./build.sh --epsw-only
```

Official builds automatically receive a incremented build number and an annotated git tag upon successful completion.

### Booting

Boot and restore using locally built firmware(only locally valid and to devices that use your trust chain):

```bash
./boot.sh local
```

Boot using publicly distributed firmware:

```bash
./boot.sh public
```

Boot an existing installation without restoring:

```bash
./boot.sh --keep-nand --no-restore local
```

### Versioning

ShiraOS uses build identifiers consisting of a generation number, release train letter and sequential build number.

For example, `1A3` identifies build 3 of the 1A release train.

Release metadata is maintained centrally in `linux/VERSIONS`. The same metadata is used by the operating system, EPSW restore archives and build tooling.

### License

ShiraOS is licensed under the emexLabs Public Source License, version 1.2 (EPSL 1.2).

See `LICENSE` for the full license terms.

## Todo

### Security Features
- [x] Personalized restores and secure boot
- [x] KTRR **(Kernel Text Read-Only Region)**
- [x] PAC **(Pointer Authentication Codes)**
- [x] SSV **(Signed System Volume)**
- [ ] SEP **(Secure Enclave Processor)**
- [ ] SPTM **(Secure Page Table Monitor)**
- [ ] EMFI **(Emex Mobile File Integrity)** (the copy peste is crezy)
- [x] KASLR **(Kernel Address Space Layout Randomization)**

### Todo
- [x] removing apt/dpkg (since those won't be on SSV, we will write our own package manager `spu` aka "Shira Package Utility" which will install packages into `/opt/bootstrap` since rootfs will be read-only and `/opt/bootstrap` won't exist by default you have to install it with a bash script later)
- [x] adding Signed System Volume (SSV)
- [x] getting rid of the deprecated UEFI support in the linux kernel
- [x] fix networking
- [x] kernel level firmlink support
- [x] Make `/etc` read-write, so create `/etc` in DATA volume initialization and use a `/etc` firmlink
- [x] `/private` path and mounts, instead of using `/mnt`, use `/private/etc`, `/private/preboot`, `/private/var`, etc
- [ ] fix firmlink problems in VFS (certain operations dont work)
- [ ] extend kernel level firmlink support to support a not defined amount of firmlinks
- [x] fix rebooting
- [x] add OTA update support, so people don't have to DFU every time
- [ ] merge `bootd.sh` and `bootr.sh` into `boot.sh`
- [ ] extend `patchlogo.sh` for the lols
- [x] rewrite `/init` in pure C
- [x] only let the init process(so PID 1) register firmlinks
- [x] rotate nonce generator once per boot
- [ ] rewrite apple's `nvram` command 1:1
- [ ] allow changing `boot-args`, by just blocking boot arguments that change what gets mounted as what (aka keeping SSV enforcement, enforcing SSV lol)
