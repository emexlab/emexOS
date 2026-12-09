# ShiraOS 1.0 (SweetPotato)

## Security Features
- [x] Personalized restores and secure boot
- [x] KTRR **(Kernel Text Read-Only Region)**
- [x] PAC **(Pointer Authentication Codes)**
- [x] SSV **(Signed System Volume)**
- [ ] SEP **(Secure Enclave Processor)**
- [ ] SPTM **(Secure Page Table Monitor)**
- [ ] EMFI **(Emex Mobile File Integrity)** (the copy peste is crezy)
- [x] KASLR **(Kernel Address Space Layout Randomization)**

## Todo
- [x] removing apt/dpkg (since those won't be on SSV, we will write our own package manager `spu` aka "Shira Package Utility" which will install packages into `/opt/bootstrap` since rootfs will be read-only and `/opt/bootstrap` won't exist by default you have to install it with a bash script later)
- [x] adding Signed System Volume (SSV)
- [x] getting rid of the deprecated UEFI support in the linux kernel
- [x] fix networking
- [x] kernel level firmlink support
- [x] Make `/etc` read-write, so create `/etc` in DATA volume initialization and use a `/etc` firmlink
- [x] `/private` path and mounts, instead of using `/mnt`, use `/private/etc`, `/private/preboot`, `/private/var`, etc
- [ ] extend kernel level firmlink support to support a not defined amount of firmlinks
- [ ] fix rebooting
- [ ] add OTA update support, so people don't have to DFU every time
- [ ] merge `bootd.sh` and `bootr.sh` into `boot.sh`
- [ ] extend `patchlogo.sh` for the lols
