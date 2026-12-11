#!/bin/sh

set -eu

# raise file descriptor limit just in case
for n in 65536 10240 4096; do
    if ulimit -n "$n" 2>/dev/null; then
        break
    fi
done

# getting mode
fetch=1
[ "${1:-}" = "--no-fetch" ] && fetch=0
FETCH=
[ $fetch = 0 ] && FETCH=--no-fetch

# getting versions
HERE=$(cd "$(dirname "$0")" && pwd)
HOST_DIR=$HERE/host
. "$HERE/VERSIONS"

# Allocate a new official build
if [ "${1:-}" = "--new-build" ]; then
    shift

    case "$#:$*" in
        0:|1:--no-fetch) ;;
        *)
            echo "usage: build.sh --new-build [--no-fetch]" >&2
            exit 1
            ;;
    esac

    lock="$HERE/.new-build.lock"

    mkdir "$lock" || {
        echo "error: another new build is active (or lock is stale)" >&2
        exit 1
    }

    trap 'rm -f "$lock/VERSIONS"; rmdir "$lock"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM

    if [ -n "$(git -C "$HERE" status --porcelain)" ]; then
        echo "error: commit your changes before allocating a new build" >&2
        exit 1
    fi

    python3 - "$HERE/VERSIONS" "$lock/VERSIONS" <<'PY'
import os
import pathlib
import re
import shutil
import sys

path, temp = map(pathlib.Path, sys.argv[1:])
text = path.read_text()

if len(re.findall(r'^SHIRA_BUILD_NUMBER=', text, re.M)) != 1:
    sys.exit("error: expected exactly one SHIRA_BUILD_NUMBER")

text, count = re.subn(
    r'^SHIRA_BUILD_NUMBER=([0-9]+)$',
    lambda m: f'SHIRA_BUILD_NUMBER={int(m[1]) + 1}',
    text,
    flags=re.M
)

if count != 1:
    sys.exit("error: invalid SHIRA_BUILD_NUMBER")

temp.write_text(text)
shutil.copymode(path, temp)
os.replace(temp, path)
PY

    . "$HERE/VERSIONS"

    echo "== allocated ShiraOS build $SHIRA_BUILD"

    BUILD_MESSAGE="ShiraOS $SHIRA_VERSION $SHIRA_RELEASE_TYPE build $SHIRA_BUILD"

    if git -C "$HERE" show-ref --verify --quiet "refs/tags/$SHIRA_BUILD"; then
        echo "error: build tag $SHIRA_BUILD already exists" >&2
        exit 1
    fi

    # Commit the allocated build number
    git -C "$HERE" add VERSIONS
    git -C "$HERE" commit -m "$BUILD_MESSAGE" -- VERSIONS

    BUILD_COMMIT=$(git -C "$HERE" rev-parse HEAD)

    # Build firmware
    sh "$0" "$@"

    # Tag only successful builds
    git -C "$HERE" tag -a "$SHIRA_BUILD" "$BUILD_COMMIT" \
        -m "$BUILD_MESSAGE"

    echo "== successfully built ShiraOS $SHIRA_BUILD"
    echo "== created Git tag $SHIRA_BUILD"

    exit 0
fi

# toolchain related stuff
EMEX64_ISA_LEVEL=${EMEX64_ISA_LEVEL:-22}
ISA_PRE_DEPENDS="Pre-Depends: isa-v$EMEX64_ISA_LEVEL-support"
EMEX64_LLVM=$(cd "${EMEX64_LLVM:-$HERE/../EmexToolchain/llvm/install/bin}" && pwd)
GCC_PREFIX=${GCC_PREFIX:-$HERE/../EmexToolchain/gcc/install}
if [ -z "${JOBS:-}" ]; then
    JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
fi

# host tools
HOSTCC=${HOSTCC:-cc}
CMAKE=${CMAKE:-cmake}
MESON=${MESON:-meson}
NINJA=${NINJA:-ninja}
KEYMAP=${KEYMAP:-us}
KERNEL_ARGS=${KERNEL_ARGS:-}

# build location
SRC=${SRC:-$HERE/src}
BUILD=${BUILD:-$HERE/build-gnu}

package_epsw() {
    echo "== creating $SHIRA_RELEASE_TYPE EPSW restore archive"
    mkdir -p "$HERE/../Build"

    "$HERE/../eBoot/Build/tools/img4" epsw \
        "$HERE/.." \
        linux \
        ShiraOS \
        "$SHIRA_VERSION" \
        "$SHIRA_BUILD" \
        "$SHIRA_RELEASE_TYPE" \
        "$SHIRA_BUILD_TRAIN" \
        EmexGeneric1,1 \
        "$HERE/../Build/Shira_${SHIRA_VERSION}_${SHIRA_BUILD}_Restore.epsw"
}

package_ota() {
    echo "== creating $SHIRA_RELEASE_TYPE OTA archive"
    mkdir -p "$HERE/../Build"
    python3 "$HOST_DIR/update_ramdisk.py" check "$HERE/Build/im4p" \
        "$SHIRA_VERSION" "$SHIRA_BUILD" "$HERE/Build/update-build.json" || {
        echo 'error: build matching update payloads with --update-only first' >&2
        return 1
    }

    "$HERE/../eBoot/Build/tools/img4" ota \
        "$HERE/.." \
        linux \
        ShiraOS \
        "$SHIRA_VERSION" \
        "$SHIRA_BUILD" \
        "$SHIRA_RELEASE_TYPE" \
        "$SHIRA_BUILD_TRAIN" \
        EmexGeneric1,1 \
        "$HERE/../Build/Shira_${SHIRA_VERSION}_${SHIRA_BUILD}_OTA.zip" \
        "$HERE/Build/im4p/update-kernelcache.im4p" \
        "$HERE/Build/im4p/update-ramdisk.im4p"
}

if [ "${1:-}" = "--ota-only" ]; then
    package_ota
    exit 0
fi

if [ "${1:-}" = "--epsw-only" ]; then
    package_epsw
    exit 0
fi

package_restore() {
    PLD_OUT="$HERE/Build"
    EBOOT="$HERE/../eBoot/Build"
    IMG4="$EBOOT/tools/img4"

    [ -s "$PLD_OUT/im4p/ramdisk.im4p" ] || {
        echo "error: missing ramdisk IM4P; run --ramdisk-only first" >&2
        exit 1
    }

    mkdir -p "$PLD_OUT/bin" "$PLD_OUT/im4p"

    "$EMEX64_LLVM/llvm-strip" --strip-debug \
        -o "$PLD_OUT/bin/linux.elf" \
        "$BUILD/linux/vmlinux"

    echo "== packing recovery kernelcache"

    "$IMG4" pack rkrn \
        "Shira $LINUX_VERSION${LINUX_LOCALVERSION:-}-lts Recovery Kernelcache" \
        "$PLD_OUT/bin/linux.elf" \
        "$PLD_OUT/im4p/linux.im4p"

    for name in ebss ebec emexlogo; do
        cp "$EBOOT/im4p/$name.im4p" \
           "$PLD_OUT/im4p/$name.im4p"
    done
}

generate_version_files() (
    ROOT=$1
    DISPLAY="ShiraOS $SHIRA_VERSION $SHIRA_STAGE"

    mkdir -p "$ROOT/usr/lib" "$ROOT/etc"

    rm -f "$ROOT/usr/lib/os-release" "$ROOT/usr/lib/issue"

    cat > "$ROOT/usr/lib/os-release" <<EOF
NAME="ShiraOS"
PRETTY_NAME="$DISPLAY"
VERSION="$SHIRA_VERSION $SHIRA_STAGE"
VERSION_ID="$SHIRA_VERSION"
BUILD_ID="$SHIRA_BUILD"
ID=shira
HOME_URL="https://emexlabs.org/"
EOF

    printf '%s (%s) (%s) %s\n\n' \
    "$DISPLAY" "$SHIRA_BUILD" "$SHIRA_RELEASE_TYPE" '\r (\l)' \
    > "$ROOT/usr/lib/issue"

    ln -sfn ../usr/lib/os-release "$ROOT/etc/os-release"
    ln -sfn ../usr/lib/issue "$ROOT/etc/issue"
)

build_system() {
    set -eu
    ROOT=$BUILD/rootfs
    PLD_OUT=$HERE/Build
    EBOOT=$HERE/../eBoot/Build
    IMG4=$EBOOT/tools/img4
    NORMAL=$BUILD/linux-system
    [ -d "$ROOT/usr" ] && [ -f "$ROOT/etc/fstab" ] || {
        echo 'error: missing installed rootfs; run a full build first' >&2
        exit 1
    }
    for name in llb eboot emexlogo; do
        [ -s "$EBOOT/im4p/$name.im4p" ] || {
            echo "error: missing firmware IM4P: $name" >&2; exit 1;
        }
    done
    if [ "$(uname -s)" = Darwin ]; then
        PATH="$(brew --prefix e2fsprogs)/sbin:$PATH"
    fi
    PATH=$PATH:/sbin:/usr/sbin
    export PATH
    for tool in mke2fs e2fsck python3; do
        command -v "$tool" >/dev/null || { echo "error: missing $tool" >&2; exit 1; }
    done
    mkdir -p "$NORMAL" "$PLD_OUT/bin" "$PLD_OUT/im4p"
    normal_make() (
        unset PKG_CONFIG_SYSROOT_DIR
        unset PKG_CONFIG_LIBDIR
        unset PKG_CONFIG_PATH
        unset CONFIG_SITE

        if [ "$(uname -s)" = Darwin ]; then
            OPENSSL_HOST=$(brew --prefix openssl@3)
            export PKG_CONFIG_PATH="$OPENSSL_HOST/lib/pkgconfig"
        fi

        HOSTCFLAGS="$KHOSTCFLAGS" "$MAKE" \
            -C "$SRC/linux" \
            O="$NORMAL" \
            ARCH=emex64 \
            LLVM="$EMEX64_LLVM/" \
            CLANG_TARGET_FLAGS_emex64=emex64-linux-gnu \
            HOSTCC="$HOSTCC" \
            LDFLAGS_vmlinux="-pie --no-dynamic-linker -z notext" \
            EXTRAVERSION="${LINUX_LOCALVERSION:-}" \
            LOCALVERSION= "$@"
    )
    echo '== configuring installed Linux kernel'

    cp "$BUILD/linux/.config" "$NORMAL/.config"

    "$SRC/linux/scripts/config" --file "$NORMAL/.config" \
        --disable SECURITY_IPE \
        --enable MD \
        --enable BLK_DEV_DM \
        --enable DM_INIT \
        --enable DM_VERITY \
        --enable CRYPTO_SHA256 \
        --enable EMEX64_SSV \
        --enable FIRMLINKS \
        --set-str LSM capability \
        --set-str INITRAMFS_SOURCE ''

    normal_make olddefconfig
    normal_make prepare

    echo '== building installed ext4 system image (2 GiB)'
    archive=$(mktemp "$BUILD/system-root.XXXXXX")
    image=$(mktemp "$PLD_OUT/bin/System.XXXXXX")
    trap 'rm -f "$archive" "$image"' EXIT
    python3 - "$ROOT" "$NORMAL" "$archive" "$HERE/packages/base.list" "$BUILD/manifests/owners" <<'PY_SYSTEM'
import io, pathlib, sys, tarfile
root, normal, archive, base_list, owners = map(pathlib.Path, sys.argv[1:])

packages = {
    line.strip()
    for line in base_list.read_text().splitlines()
    if line.strip() and not line.lstrip().startswith('#')
}

excluded = set()
selected = set()

for line in owners.read_text().splitlines():
    fields = line.split('\t')
    if len(fields) < 2:
        continue

    path, package = fields[:2]
    path = path.removeprefix('./').lstrip('/')

    if path.startswith('usr/sbin/'):
        path = 'usr/bin/' + path[len('usr/sbin/'):]

    if package in packages:
        selected.add(path)
    else:
        excluded.add(path)

excluded -= selected
replacements = {}
def owner(info):
    info.uid = info.gid = 0
    info.uname = info.gname = 'root'
    name = './' + info.name.removeprefix('./')
    if name == './boot' or name.startswith('./boot/'):
        return None
    if name in replacements or name == './etc/fstab':
        return None
    if not info.isdir():
        if name.removeprefix('./') in excluded:
            return None
    return info
with tarfile.open(archive, 'w', format=tarfile.PAX_FORMAT) as tar:
    tar.add(root, arcname='.', filter=owner)
    fstab = (root / 'etc/fstab').read_text().replace('PARTLABEL=emex64-root', 'PARTLABEL=System')
    data = fstab.encode()
    entry = tarfile.TarInfo('./etc/fstab')
    entry.mode = 0o644
    entry.size = len(data)
    tar.addfile(entry, io.BytesIO(data))
    for name, path in replacements.items():
        entry = tar.gettarinfo(str(path), arcname=name)
        entry.uid = entry.gid = 0
        entry.uname = entry.gname = 'root'
        entry.mode = 0o644
        with path.open('rb') as f:
            tar.addfile(entry, f)
PY_SYSTEM
    stage=$(mktemp -d "$BUILD/system-stage.XXXXXX")
    trap 'rm -rf "$stage"; rm -f "$archive" "$image"' EXIT

    tar -xf "$archive" -C "$stage"

    cp -a "$HERE/rootfs-gnu/." "$stage/"

    generate_version_files "$stage"

    mkdir -p "$stage/private/preboot"
    mkdir -p "$stage/private/system"
    mkdir -p "$stage/private/data"

    while read -r target source; do
        case "$target" in
            ''|\#*) continue ;;
        esac

        mkdir -p "$stage$target"

    done < "$stage/usr/share/firmlinks"

    # boot payloads live on the Firmware partition
    rm -rf "$stage/mnt"
    rm -rf "$stage/boot"
    mkdir -p "$stage/boot"
    chmod 755 "$stage/boot"

    rm -rf \
        "$stage/boot" \
        "$stage/etc/apt" \
        "$stage/etc/dpkg" \
        "$stage/var/lib/apt" \
        "$stage/var/lib/dpkg" \
        "$stage/var/cache/apt" \
        "$stage/var/log/apt" \
        "$stage/usr/share/apt" \
        "$stage/usr/share/dpkg" \
        "$stage/usr/lib/apt" \
        "$stage/usr/lib/dpkg"
    
    echo '== provisioning system accounts'
    python3 "$HOST_DIR/sysusers.py" "$stage"

    echo '== fixing System directory permissions'

    chmod 755 "$stage/usr" \
              "$stage/usr/bin" \
              "$stage/usr/lib" \
              "$stage/usr/lib/systemd" \
              "$stage/etc" \
              "$stage/private"

    chmod 700 "$stage/root"
    chmod 1777 "$stage/tmp"

    echo '== staging /etc for Data volume'
    STAGED_DATA=$BUILD/staged
    rm -rf "$STAGED_DATA"
    mkdir -p "$STAGED_DATA"
    mv "$stage/etc" "$STAGED_DATA/etc"
    mkdir -p "$stage/etc"
    chmod 755 "$stage/etc"

    "$GCC_PREFIX/bin/emex64e-linux-gnu-gcc" \
        --sysroot="$BUILD/sysroot" \
        -O2 -Wall -Wextra \
        "$HERE/local/init/main.c" \
        -o "$stage/init" -lcrypto

    MINIZIP="$HERE/src/zlib/contrib/minizip"

    echo '== building softwareupdated'
    "$GCC_PREFIX/bin/emex64e-linux-gnu-gcc" \
        --sysroot="$BUILD/sysroot" \
        -O2 -Wall -Wextra \
        -I"$MINIZIP" \
        "$HERE/local/softwareupdated/main.c" \
        "$MINIZIP/unzip.c" \
        "$MINIZIP/ioapi.c" \
        -o "$stage/usr/bin/softwareupdated" \
        -lz -lplist-2.0 -lcurl -lcrypto

    echo '== building nvram'
    "$GCC_PREFIX/bin/emex64e-linux-gnu-gcc" \
        --sysroot="$BUILD/sysroot" \
        -O2 -Wall -Wextra \
        "$HERE/local/nvram/main.c" \
        "$HERE/local/nvram/nvram.c" \
        -o "$stage/sbin/nvram"

    echo '== creating SSV image'
    mke2fs -q -F -t ext4 -b 4096 -L System -m 0 -E root_owner=0:0 -d "$stage" "$image" 524288
    
    echo '== normalizing System filesystem ownership'
    python3 "$HOST_DIR/fix_ownership.py" "$stage" "$image"

    e2fsck -fy "$image"
    resize2fs -M "$image"

    echo '== SSV cannot break, breaking SSV means bootloop'
    debugfs -w -R "rmdir /lost+found" "$image"

    echo '== sealing System volume'
    SSV_METADATA=$(python3 "$HOST_DIR/seal_system.py" "$image")
    eval "$SSV_METADATA"

    echo "== SSV root hash: $SSV_ROOT_HASH"

    DM_TABLE="System,,,ro,0 $SSV_SECTORS verity 1"
    DM_TABLE="$DM_TABLE PARTLABEL=System PARTLABEL=System"
    DM_TABLE="$DM_TABLE 4096 4096"
    DM_TABLE="$DM_TABLE $SSV_DATA_BLOCKS $SSV_HASH_START"
    DM_TABLE="$DM_TABLE sha256 $SSV_ROOT_HASH $SSV_SALT"
    DM_TABLE="$DM_TABLE 1 panic_on_corruption"

    SSV_CMDLINE="root=/dev/dm-0 rootfstype=ext4 ro rootwait init=/init"
    SSV_CMDLINE="$SSV_CMDLINE rootflags=noload"
    SSV_CMDLINE="$SSV_CMDLINE dm-mod.waitfor=PARTLABEL=System"
    SSV_CMDLINE="$SSV_CMDLINE dm-mod.create=\"$DM_TABLE\""
    SSV_CMDLINE="$SSV_CMDLINE quiet loglevel=0"
    SSV_CMDLINE="$SSV_CMDLINE systemd.show_status=false bootlogo"

    echo '== building SSV-enabled Linux kernel'

    "$SRC/linux/scripts/config" --file "$NORMAL/.config" \
        --set-str CMDLINE "$SSV_CMDLINE"

    normal_make olddefconfig

    for option in DM_INIT DM_VERITY EMEX64_SSV; do
        grep -qx "CONFIG_${option}=y" "$NORMAL/.config" || {
            echo "error: missing CONFIG_${option}" >&2
            exit 1
        }
    done

    normal_make -j "$JOBS" vmlinux Image

    echo '== preparing installed KernelCache'

    "$EMEX64_LLVM/llvm-strip" --strip-debug -o "$PLD_OUT/bin/kernelcache.elf" "$NORMAL/vmlinux"

    if ! strings "$PLD_OUT/bin/kernelcache.elf" | grep -F "$SSV_ROOT_HASH" >/dev/null; then
        echo "error: KernelCache missing SSV root hash" >&2
        exit 1
    fi

    echo '== KernelCache contains SSV root hash'

    mv "$image" "$PLD_OUT/bin/System.ext4"
    echo '== packing installed Linux payloads'

    "$IMG4" pack krnl \
        "Shira $LINUX_VERSION Kernelcache" \
        "$PLD_OUT/bin/kernelcache.elf" \
        "$PLD_OUT/im4p/kernelcache.im4p"

    "$IMG4" pack syst \
        "Shira System" \
        "$PLD_OUT/bin/System.ext4" \
        "$PLD_OUT/im4p/System.im4p"

    for name in llb eboot emexlogo; do
        cp "$EBOOT/im4p/$name.im4p" \
        "$PLD_OUT/im4p/$name.im4p"
done
}

apply() {
    dir=$1 patch=$2
    [ -f "$patch" ] || return 0
    sum=$(cksum < "$patch" | cut -d' ' -f1)
    if [ "$(cat "$dir/.emex64-applied" 2>/dev/null)" != "$sum" ]; then
        echo "== applying $(basename "$patch")"
        if [ -f "$dir/.emex64-applied" ]; then
            (cd "$dir" && git checkout -- .)
        fi
        (cd "$dir" && git apply --whitespace=nowarn "$patch")
        echo "$sum" > "$dir/.emex64-applied"
    fi
}

kmake() {
    unset PKG_CONFIG_SYSROOT_DIR
    unset PKG_CONFIG_LIBDIR
    unset PKG_CONFIG_PATH
    unset CONFIG_SITE

    if [ "$(uname -s)" = Darwin ]; then
        OPENSSL_HOST=$(brew --prefix openssl@3)
        export PKG_CONFIG_PATH="$OPENSSL_HOST/lib/pkgconfig"
    fi

    HOSTCFLAGS="$KHOSTCFLAGS" "$MAKE" \
        -C "$SRC/linux" \
        O="$BUILD/linux" \
        ARCH=emex64 \
        LLVM="$EMEX64_LLVM/" \
        CLANG_TARGET_FLAGS_emex64=emex64-linux-gnu \
        HOSTCC="$HOSTCC" \
        LDFLAGS_vmlinux="-pie --no-dynamic-linker -z notext" \
        EXTRAVERSION="${LINUX_LOCALVERSION:-}" \
        LOCALVERSION= "$@"
}

configure_recovery_kernel() {
    VTKEYMAP=$SRC/linux/drivers/tty/vt/defkeymap.c_shipped
    if [ "$KEYMAP" = de ]; then
        cmp -s "$HERE/keymaps/defkeymap-de.c" "$VTKEYMAP" ||
            cp "$HERE/keymaps/defkeymap-de.c" "$VTKEYMAP"
    else
        (cd "$SRC/linux" && git checkout -- drivers/tty/vt/defkeymap.c_shipped)
    fi
    "$SRC/linux/scripts/config" --file "$BUILD/linux/.config" \
        --enable BLK_DEV_INITRD \
        --enable RD_GZIP \
        --set-str INITRAMFS_SOURCE "" \
        --set-str CMDLINE "root=PARTLABEL=emex64-root rootfstype=ext4 rootwait rw${KERNEL_ARGS:+ $KERNEL_ARGS}"
    kmake olddefconfig >/dev/null
    for option in BLK_DEV_INITRD RD_GZIP; do
        grep -qx "CONFIG_${option}=y" "$BUILD/linux/.config" || {
            echo "Linux configuration did not enable CONFIG_${option}" >&2
            exit 1
        }
    done
}

gnu_make4() {
    command -v "$1" >/dev/null 2>&1 && "$1" --version 2>/dev/null | head -1 | grep -Eq 'GNU Make ([4-9]|[1-9][0-9])\.'
}

build_update() (
    set -eu
    UPDATE=$BUILD/linux-update
    PLD_OUT=$HERE/Build
    IMG4=$HERE/../eBoot/Build/tools/img4
    [ -s "$BUILD/linux/.config" ] || { echo 'error: missing recovery kernel config' >&2; exit 1; }
    [ -d "$BUILD/staged/etc" ] || { echo 'error: run --system-only first' >&2; exit 1; }
    for name in llb eboot emexlogo kernelcache System; do
        [ -s "$PLD_OUT/im4p/$name.im4p" ] || { echo "error: missing $name.im4p" >&2; exit 1; }
    done
    mkdir -p "$UPDATE" "$PLD_OUT/bin" "$PLD_OUT/im4p"
    rm -f "$PLD_OUT/update-build.json"
    work=$(mktemp -d "$BUILD/update.XXXXXX")
    trap 'rm -rf "$work"' EXIT
    update_make() (
        unset PKG_CONFIG_SYSROOT_DIR PKG_CONFIG_LIBDIR PKG_CONFIG_PATH CONFIG_SITE
        if [ "$(uname -s)" = Darwin ]; then
            export PKG_CONFIG_PATH="$(brew --prefix openssl@3)/lib/pkgconfig"
        fi
        HOSTCFLAGS="$KHOSTCFLAGS" "$MAKE" -C "$SRC/linux" O="$UPDATE" \
            ARCH=emex64 LLVM="$EMEX64_LLVM/" CLANG_TARGET_FLAGS_emex64=emex64-linux-gnu \
            HOSTCC="$HOSTCC" LDFLAGS_vmlinux="-pie --no-dynamic-linker -z notext" \
            EXTRAVERSION="${LINUX_LOCALVERSION:-}" LOCALVERSION= "$@"
    )
    echo '== configuring UpdateKernelCache'
    cp "$BUILD/linux/.config" "$UPDATE/.config"
    "$SRC/linux/scripts/config" --file "$UPDATE/.config" \
        --disable EMEX64_SSV --enable BLK_DEV_INITRD --enable RD_LZ4 \
        --enable DEVTMPFS --set-str INITRAMFS_SOURCE '' \
        --set-str CMDLINE 'rdinit=/init restore-ui quiet loglevel=0'
    update_make olddefconfig
    for option in BLK_DEV_INITRD RD_LZ4 DEVTMPFS; do
        grep -qx "CONFIG_${option}=y" "$UPDATE/.config" || {
            echo "error: update kernel missing CONFIG_${option}" >&2; exit 1;
        }
    done
    update_make -j "$JOBS" vmlinux
    "$EMEX64_LLVM/llvm-strip" --strip-debug -o "$work/update-kernelcache.elf" "$UPDATE/vmlinux"
    "$IMG4" pack rkrn "Shira $LINUX_VERSION Update KernelCache" \
        "$work/update-kernelcache.elf" "$work/update-kernelcache.im4p"

    echo '== building updated and UpdateRamDisk'
    "$GCC_PREFIX/bin/emex64e-linux-gnu-gcc" \
        --sysroot="$BUILD/sysroot" \
        -O2 -Wall -Wextra -static -pthread -DUPDATED_EXPERIMENTAL_SINGLE_SLOT \
        -I "$HERE/local/restored" \
        -I "$HERE/../eBoot/lib/libimg4pq/include/public" \
        -I "$HERE/overlay/linux/include/uapi" \
        "$HERE/local/updated/main.c" \
        "$HERE/local/restored/restore_img4.c" \
        "$HERE/../eBoot/lib/libimg4pq/src/der.c" \
        -o "$work/updated" -lcrypto -lz -ldl
    python3 "$HOST_DIR/update_ramdisk.py" create "$work/updated" \
        "$BUILD/staged/etc" "$HERE/local/updated/migration.list" "$work/update-ramdisk.cpio"
    lz4 -l -1 -c "$work/update-ramdisk.cpio" > "$work/update-ramdisk.cpio.lz4"
    "$IMG4" pack rdsk 'Shira Update RamDisk' "$work/update-ramdisk.cpio.lz4" \
        "$work/update-ramdisk.im4p"
    mv "$work/update-kernelcache.elf" "$work/update-ramdisk.cpio.lz4" "$PLD_OUT/bin/"
    mv "$work/update-kernelcache.im4p" "$work/update-ramdisk.im4p" "$PLD_OUT/im4p/"
    python3 "$HOST_DIR/update_ramdisk.py" stamp "$PLD_OUT/im4p" \
        "$SHIRA_VERSION" "$SHIRA_BUILD" "$PLD_OUT/update-build.json"
)

if [ "${1:-}" = "--only-kernel" ] || [ "${1:-}" = "--system-only" ] || [ "${1:-}" = "--update-only" ]; then
    [ -f "$SRC/linux/Makefile" ] && [ -f "$BUILD/linux/.config" ] || {
        echo "error: run a full Linux build first" >&2
        exit 1
    }
    [ "${1:-}" != "--only-kernel" ] || [ -s "$HERE/Build/im4p/ramdisk.im4p" ] || {
        echo "error: run --ramdisk-only first" >&2
        exit 1
    }
    if [ "$(uname -s)" = Darwin ]; then
        BREW=$(brew --prefix 2>/dev/null || echo /opt/homebrew)
        for p in make gnu-sed findutils coreutils grep gawk bison flex ncurses; do
            d=$BREW/opt/$p/libexec/gnubin
            case $p in
                ncurses|bison|flex) d=$BREW/opt/$p/bin ;;
                gawk) d=$BREW/opt/$p/bin ;;
            esac
            [ ! -d "$d" ] || PATH=$d:$PATH
        done
    fi
    PATH=$BUILD/host-bin:$PATH
    export PATH
    if [ -z "${MAKE:-}" ] || ! gnu_make4 "$MAKE"; then
        MAKE=
        for m in gmake make; do
            if gnu_make4 $m; then MAKE=$m; break; fi
        done
    fi
    [ -n "$MAKE" ] || { echo "build.sh needs GNU Make 4.0 or newer (on macOS: brew install make)" >&2; exit 1; }

    apply "$SRC/linux" "$HERE/patches/linux.patch"
    cp -R "$HERE/overlay/linux/." "$SRC/linux/"

    KHOSTCFLAGS=
    if [ "$(uname -s)" != Linux ]; then
        HOSTINC=$BUILD/host-include
        mkdir -p "$HOSTINC"
        cp "$SRC/glibc/elf/elf.h" "$HOST_DIR/byteswap.h" "$HOST_DIR/host-compat.h" "$HOSTINC/"
        KHOSTCFLAGS="-I$HOSTINC -include $HOSTINC/host-compat.h"
    fi

    DEFCONFIG=$HERE/overlay/linux/arch/emex64/configs/emex64_defconfig
    cmp -s "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64" || {
        kmake emex64_defconfig
        cp "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64"
    }
    configure_recovery_kernel
    if [ "${1:-}" = "--update-only" ]; then
        build_update
        exit 0
    fi
    if [ "${1:-}" = "--system-only" ]; then
        build_system
        if [ -s "$HERE/Build/im4p/ramdisk.im4p" ] && [ -s "$BUILD/linux/vmlinux" ]; then
            package_restore
            package_epsw
        else
            echo "== run --ramdisk-only and --epsw-only after building the recovery kernel"
        fi
        exit 0
    fi
    echo "== rebuilding Linux $LINUX_VERSION kernel only"
    kmake -j "$JOBS" vmlinux
    package_restore
    exit 0
fi

# Restore ramdisk creation
build_ramdisk() {
    echo "== building Linux recovery ramdisk payloads"

    OUT="$HERE/../Build"
    EBOOT="$HERE/../eBoot/Build"
    IMG4="$EBOOT/tools/img4"

    mkdir -p "$OUT"

    RAMDISK=$BUILD/ramdisk
    RAMDISK_LIST=$HERE/packages/ramdisk.list

    [ -s "$RAMDISK_LIST" ] || { echo "error: missing or empty $RAMDISK_LIST" >&2; exit 1; }
    [ -d "$ROOT" ] || { echo "error: missing $ROOT; run a full build first" >&2; exit 1; }
    [ -s "$MANIFESTS/owners" ] || { echo "error: missing package manifests; run a full build first" >&2; exit 1; }
    [ -f "$BUILD/linux/vmlinux" ] || { echo "error: missing vmlinux; run a full build first" >&2; exit 1; }

    rm -rf "$RAMDISK"
    mkdir -p "$RAMDISK/sbin" "$RAMDISK/usr/bin" "$RAMDISK/usr/sbin" "$RAMDISK/usr/lib"

    echo "== building restored"

    "$GCC_PREFIX/bin/emex64e-linux-gnu-gcc" \
        --sysroot="$BUILD/sysroot" \
        -O2 -Wall -Wextra -pthread \
        -I "$HERE/../eBoot/lib/libimg4pq/include/public" \
        -I "$HERE/overlay/linux/include/uapi" \
        "$HERE/local/restored/main.c" \
        "$HERE/local/restored/restore_img4.c" \
        "$HERE/../eBoot/lib/libimg4pq/src/der.c" \
        -o "$RAMDISK/sbin/restored" -lcrypto

    chmod 755 "$RAMDISK/sbin/restored"

    awk -F '\t' '
        NR == FNR {
            if ($1 != "" && $1 !~ /^#/)
                packages[$1] = 1
            next
        }
        $2 in packages { print $1 }
    ' "$RAMDISK_LIST" "$MANIFESTS/owners" > "$BUILD/ramdisk.files.raw"

    # The installed rootfs omits documentation and merges usr/sbin into usr/bin.
    while IFS= read -r p; do
        case $p in usr/sbin/*) p=usr/bin/${p#usr/sbin/} ;; esac
        if [ -e "$ROOT/$p" ] || [ -L "$ROOT/$p" ]; then
            printf '%s\n' "$p"
        fi
    done < "$BUILD/ramdisk.files.raw" > "$BUILD/ramdisk.files"
    LC_ALL=C sort -u "$BUILD/ramdisk.files" -o "$BUILD/ramdisk.files"
    rm -f "$BUILD/ramdisk.files.raw"
    [ -s "$BUILD/ramdisk.files" ] || { echo "error: no ramdisk files selected" >&2; exit 1; }

    (cd "$ROOT" && tar cf "$BUILD/ramdisk.tar" -T "$BUILD/ramdisk.files")
    (cd "$RAMDISK" && tar xf "$BUILD/ramdisk.tar")
    rm -f "$BUILD/ramdisk.tar"
    [ -x "$RAMDISK/usr/bin/bash" ] || { echo "error: Bash missing from ramdisk" >&2; exit 1; }

    for d in bin sbin lib; do
        ln -sfn "usr/$d" "$RAMDISK/$d"
    done

    mkdir -p "$RAMDISK"/dev "$RAMDISK"/proc \
        "$RAMDISK"/sys "$RAMDISK"/run \
        "$RAMDISK"/tmp "$RAMDISK"/etc \
        "$RAMDISK"/root "$RAMDISK"/mnt

    ln -sfn bash "$RAMDISK/usr/bin/sh"

    # Minimal restore database
    cat > "$RAMDISK/etc/passwd" <<'EOF'
root:x:0:0:root:/root:/bin/zsh
EOF

    cat > "$RAMDISK/etc/group" <<'EOF'
root:x:0:
EOF

    cat > "$RAMDISK/etc/shadow" <<'EOF'
root:!:0:0:99999:7:::
EOF

    cat > "$RAMDISK/etc/nsswitch.conf" <<'EOF'
passwd: files
group: files
shadow: files
hosts: files dns
EOF

    chmod 644 "$RAMDISK/etc/passwd"
    chmod 644 "$RAMDISK/etc/group"
    chmod 600 "$RAMDISK/etc/shadow"

    cat > "$RAMDISK/init" <<'EOF'
#!/bin/bash

# we need proc first before checking for verbose lol
mount -t proc proc /proc

# is it verbose?
VERBOSE=0
case " $(cat /proc/cmdline) " in
    *" -v "*) VERBOSE=1 ;;
esac

log()
{
    if [ "$VERBOSE" -eq 1 ]; then
        printf 'restore: %s\n' "$*"
    fi
}

fatal()
{
    printf 'restore: FATAL: %s\n' "$*" >&2
    while true; do
        sleep 3600
    done
}

# we run as root
cd /root

log "preparing POSIX environment"
export PATH=/usr/bin:/usr/sbin:/bin:/sbin
export HOME=/root
export TERM=vt100
export SHELL=zsh
export PS1='%B%F{cyan}shira%f%b:%B%F{blue}%~%f%b# '

# we need SSV
log "sealing restore ramdisk"
mount -o remount,ro,restoreramdisk / ||
    fatal "Failed to seal restore ramdisk"

log "creating mounts"
mount -t devtmpfs devtmpfs /dev
mount -t sysfs sysfs /sys
# do not allow any execution from payloads
# the attacker may has supplied
mount -t tmpfs -o rw,nosuid,nodev,noexec,mode=1777 tmpfs /tmp
mount -t tmpfs -o rw,nosuid,nodev,noexec,mode=0755 tmpfs /run

log "configuring USB restore interface"

mount -t configfs configfs /sys/kernel/config ||
    fatal "Failed to mount configfs"

GADGET=/sys/kernel/config/usb_gadget/shira

mkdir -p "$GADGET" ||
    fatal "Failed to create USB gadget"

echo 0xe640 > "$GADGET/idVendor"
echo 0x0004 > "$GADGET/idProduct"
echo 0x0200 > "$GADGET/bcdUSB"
echo 0x0100 > "$GADGET/bcdDevice"

mkdir -p "$GADGET/strings/0x409"
echo "emexLabs" > "$GADGET/strings/0x409/manufacturer"
echo "Shira Restore" > "$GADGET/strings/0x409/product"

mkdir -p "$GADGET/configs/c.1/strings/0x409"
echo "Restore" > "$GADGET/configs/c.1/strings/0x409/configuration"
echo 250 > "$GADGET/configs/c.1/MaxPower"

mkdir -p "$GADGET/functions/ffs.restore"

ln -s "$GADGET/functions/ffs.restore" \
    "$GADGET/configs/c.1/ffs.restore"

mkdir -p /run/restore-usb

mount -t functionfs restore /run/restore-usb ||
    fatal "Failed to mount FunctionFS"

[ -e /run/restore-usb/ep0 ] ||
    fatal "FunctionFS ep0 missing"

log "starting restored"

/sbin/restored ||
    fatal "restored terminated"
EOF

    chmod 755 "$RAMDISK/init"
    chmod 1777 "$RAMDISK/tmp"

    cp -a "$ROOT/usr/lib/"*.so* "$RAMDISK/usr/lib/"

    STAGED_DATA=$BUILD/staged
    [ -d "$STAGED_DATA/etc" ] || { echo "error: missing $STAGED_DATA/etc; run build_system first" >&2; exit 1; }
    mkdir -p "$RAMDISK/staged"
    cp -a "$STAGED_DATA/etc" "$RAMDISK/staged/etc"

    PLD_OUT=$HERE/Build

    mkdir -p "$PLD_OUT/bin" "$PLD_OUT/im4p"

    (cd "$RAMDISK" && find . -print > "$BUILD/ramdisk.cpio.files" && cpio -o -H newc < "$BUILD/ramdisk.cpio.files" > "$BUILD/ramdisk.cpio")
    lz4 -l -1 -c "$BUILD/ramdisk.cpio" > "$PLD_OUT/bin/ramdisk.cpio.lz4"
    rm -f "$BUILD/ramdisk.cpio" "$BUILD/ramdisk.cpio.files"
    "$IMG4" pack rdsk "emexOS Linux Ramdisk" "$PLD_OUT/bin/ramdisk.cpio.lz4" "$PLD_OUT/im4p/ramdisk.im4p"
    package_restore
}

if [ "${1:-}" = "--ramdisk-only" ]; then
    ROOT=$BUILD/rootfs
    MANIFESTS=$BUILD/manifests
    build_ramdisk
    exit 0
fi

# dependency checks (the boring part...)
if [ "$(uname -s)" = Darwin ]; then
    BREW=$(brew --prefix 2>/dev/null || echo /opt/homebrew)
    for p in make gnu-sed findutils coreutils grep gawk bison flex ncurses e2fsprogs; do
        d=$BREW/opt/$p/libexec/gnubin
        case $p in
        ncurses|bison|flex) d=$BREW/opt/$p/bin ;;
        gawk) d=$BREW/opt/$p/bin ;;
        e2fsprogs) d=$BREW/opt/$p/sbin ;;
        esac
        if [ ! -d "$d" ]; then
            echo "on macOS build.sh needs these from Homebrew:" >&2
            echo "    brew install make gnu-sed findutils coreutils grep gawk bison flex ncurses e2fsprogs meson ninja gperf pkgconf cmake" >&2
            exit 1
        fi
        PATH=$d:$PATH
    done
    export PATH
fi

if [ "$(uname -s)" = Darwin ]; then
    for p in m4 gettext automake autoconf; do
        [ -d "$BREW/opt/$p/bin" ] && PATH=$BREW/opt/$p/bin:$PATH
    done
    [ -d "$BREW/opt/libtool/libexec/gnubin" ] && PATH=$BREW/opt/libtool/libexec/gnubin:$PATH
    export PATH
fi

PATH=$PATH:/sbin:/usr/sbin
for t in autoreconf libtoolize autopoint perl; do
    command -v "$t" >/dev/null 2>&1 ||
        { echo "build.sh needs $t (on macOS: brew install autoconf automake libtool gettext)" >&2; exit 1; }
done
for t in mke2fs debugfs pkg-config gawk bison gperf "$MESON" "$NINJA"; do
    command -v "$t" >/dev/null 2>&1 || { echo "build.sh needs $t" >&2; exit 1; }
done

TARGET=emex64e-linux-gnu    # has pac
HOST=$TARGET

GCC_SUM=$(find "$HERE/../EmexToolchain/gcc/overlay" "$HERE/../EmexToolchain/gcc/patches" "$HERE/../EmexToolchain/gcc/build.sh" -type f | LC_ALL=C sort | while read -r f; do cat "$f"; done | cksum | cut -d' ' -f1)

PYTHON=
for p in "${PYTHON3:-}" $(which -a python3 2>/dev/null) /usr/bin/python3 \
         /opt/homebrew/bin/python3 /usr/local/bin/python3; do
    [ -n "$p" ] && [ -x "$p" ] || continue
    if "$p" -c 'import jinja2' 2>/dev/null; then PYTHON=$p; break; fi
done
[ -n "$PYTHON" ] || { echo "build.sh needs a python3 with jinja2 (pip3 install jinja2) for systemd." >&2; exit 1; }


if [ -z "${MAKE:-}" ] || ! gnu_make4 "$MAKE"; then
    MAKE=
    for m in gmake make; do
        if gnu_make4 $m; then MAKE=$m; break; fi
    done
fi
[ -n "$MAKE" ] || { echo "build.sh needs GNU Make 4.0 or newer (on macOS: brew install make)" >&2; exit 1; }

# the actual building process

detach_glibc_volume() {
    mount | grep -q " on $BUILD/glibc-volume " || return 0
    hdiutil detach -quiet "$BUILD/glibc-volume" 2>/dev/null || hdiutil detach -quiet -force "$BUILD/glibc-volume"
}

if [ -d "$BUILD" ] && [ "$(cat "$BUILD/.target" 2>/dev/null)" != "$TARGET $GCC_SUM" ]; then
    echo "== building for $TARGET with GCC $GCC_SUM: starting over in $BUILD"
    detach_glibc_volume
    rm -rf "$BUILD"
fi

mkdir -p "$BUILD"
echo "$TARGET $GCC_SUM" > "$BUILD/.target"

mkdir -p "$BUILD/host-bin"
ln -sf "$(command -v "$MAKE")" "$BUILD/host-bin/make"
ln -sf "$(command -v "$MAKE")" "$BUILD/host-bin/gnumake"
ln -sf "$PYTHON" "$BUILD/host-bin/python3"

for c in ncursesw6-config ncurses6-config ncursesw5-config ncurses5-config; do
    printf '#!/bin/sh\n# not the build machine'"'"'s ncurses (build.sh)\nexit 1\n' > "$BUILD/host-bin/$c"
    chmod 755 "$BUILD/host-bin/$c"
done

# okay okay one more
PATH=$BUILD/host-bin:$PATH
export PATH

SYSROOT=$BUILD/sysroot
mkdir -p "$SRC" "$BUILD" "$SYSROOT/usr/bin" "$SYSROOT/usr/sbin" "$SYSROOT/usr/lib"
for d in bin sbin lib; do
    [ -e "$SYSROOT/$d" ] || ln -s "usr/$d" "$SYSROOT/$d"
done

# the apt type shit
MANIFESTS=$BUILD/manifests
mkdir -p "$MANIFESTS"
touch "$MANIFESTS/owners"
if grep -q -v "	.*	" "$MANIFESTS/owners" || [ "$(cat "$MANIFESTS/.format" 2>/dev/null)" != 2 ]; then
    : > "$MANIFESTS/owners"
    echo 2 > "$MANIFESTS/.format"
fi
rm -f "$MANIFESTS/.current"

once() {
    [ ! -f "$BUILD/$1/.emex64-installed" ] || ! grep -q "	$1	" "$MANIFESTS/owners"
}
installed() {
    : > "$BUILD/$1/.emex64-installed"
}

pkg_close() {
    [ -f "$MANIFESTS/.current" ] || return 0
    IFS='	' read -r pkg_name pkg_version pkg_root < "$MANIFESTS/.current"
    rm -f "$MANIFESTS/.current"
    [ -d "$pkg_root" ] || return 0
    "$PYTHON" "$HERE/host/pkgclose.py" "$MANIFESTS" "$pkg_root" "$pkg_name" "$pkg_version"
}

stage() {
    STAGE=$BUILD/.pkgroot/$1
    rm -rf "$STAGE"
    mkdir -p "$STAGE"
}
unstage() {
    "$PYTHON" "$HERE/host/pkgstage.py" "$STAGE" "$SYSROOT" "$MANIFESTS/lists/$1"
    rm -rf "$STAGE"
}

owns() {
    mkdir -p "$MANIFESTS/lists"
    grep -q -x -F "$2" "$MANIFESTS/lists/$1" 2>/dev/null || echo "$2" >> "$MANIFESTS/lists/$1"
}

pkg_local() {
    pkg_local_var=$(printf '%s' "$1" | tr 'a-z' 'A-Z' | tr -c 'A-Z0-9' '_')
    case $pkg_local_var in
    [0-9]*) pkg_local_var=PKG_$pkg_local_var ;;
    esac
    eval "printf '%s' \"\${${pkg_local_var}_LOCALVERSION:-}\""
}
pkg() {
    pkg_close
    printf '%s\t%s\t%s\n' "$1" "${2:-0}$(pkg_local "$1")" "${3:-$SYSROOT}" > "$MANIFESTS/.current"
    : > "$MANIFESTS/.mark"
    sleep 0.05
}

# to clone and fetch sources
clone() {
    dir=$1 tag=$2
    shift 2
    [ -d "$dir/.git" ] && return 0
    [ $fetch = 1 ] || { echo "no checkout at $dir" >&2; exit 1; }
    for url; do
        echo "== fetching $tag from $url"
        git clone --depth 1 --branch "$tag" "$url" "$dir" && return 0
        rm -rf "$dir"
    done
    echo "could not fetch $tag" >&2
    exit 1
}

tarball() {
    dir=$1
    shift
    [ -d "$dir" ] && return 0
    [ $fetch = 1 ] || { echo "no sources at $dir" >&2; exit 1; }
    for url; do
        echo "== fetching $url"
        if curl -fSL --progress-bar --connect-timeout 30 --speed-limit 1024 --speed-time 60 \
                --retry 2 --max-time 900 -o "$dir.tar" "$url"; then
            mkdir -p "$dir"
            if tar xf "$dir.tar" -C "$dir" --strip-components=1; then
                rm -f "$dir.tar"
                return 0
            fi
            rm -rf "$dir"
        fi
    done
    rm -f "$dir.tar"
    echo "could not fetch $(basename "$dir")" >&2
    exit 1
}

# if mom says no, ask dad x3
gnu() {
    u=${3:-$1}
    tarball "$SRC/$1" \
        "https://ftpmirror.gnu.org/gnu/$1/$1-$2.tar.xz" \
        "https://ftp.gnu.org/gnu/$1/$1-$2.tar.xz" \
        "https://ftpmirror.gnu.org/gnu/$1/$1-$2.tar.gz" \
        "https://ftp.gnu.org/gnu/$1/$1-$2.tar.gz" \
        "http://archive.ubuntu.com/ubuntu/pool/main/$(echo "$u" | cut -c1)/$u/${u}_$2.orig.tar.xz"
}

# now let's ask them
clone "$SRC/linux" "$LINUX_VERSION" \
    https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git \
    https://github.com/gregkh/linux.git
clone "$SRC/glibc" "glibc-$GLIBC_VERSION" \
    https://sourceware.org/git/glibc.git \
    https://github.com/bminor/glibc.git
clone "$SRC/systemd" "v$SYSTEMD_VERSION" \
    https://github.com/systemd/systemd.git
tarball "$SRC/ncurses" \
    "https://ftpmirror.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "https://invisible-island.net/archives/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/n/ncurses/ncurses_$NCURSES_VERSION+20250216.orig.tar.gz"
# (the Debian name of a libedit version is the other way around: 3.1-DATE)
tarball "$SRC/libedit" \
    "https://thrysoee.dk/editline/libedit-$LIBEDIT_VERSION.tar.gz" \
    "https://www.thrysoee.dk/editline/libedit-$LIBEDIT_VERSION.tar.gz" \
    "https://deb.debian.org/debian/pool/main/libe/libedit/libedit_${LIBEDIT_VERSION#*-}-${LIBEDIT_VERSION%-*}.orig.tar.gz"
tarball "$SRC/dialog" \
    "https://invisible-island.net/archives/dialog/dialog-$DIALOG_VERSION.tgz" \
    "https://invisible-mirror.net/archives/dialog/dialog-$DIALOG_VERSION.tgz" \
    "https://deb.debian.org/debian/pool/main/d/dialog/dialog_$DIALOG_VERSION.orig.tar.gz"
tarball "$SRC/bash" \
    "https://ftpmirror.gnu.org/gnu/bash/bash-$GNU_BASH_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/bash/bash-$GNU_BASH_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/b/bash/bash_$GNU_BASH_VERSION.orig.tar.xz"
gnu coreutils "$COREUTILS_VERSION"
gnu findutils "$FINDUTILS_VERSION"
gnu grep "$GREP_VERSION"
gnu sed "$SED_VERSION"
gnu diffutils "$DIFFUTILS_VERSION"
gnu gzip "$GZIP_VERSION"
tarball "$SRC/tar" \
    "https://ftpmirror.gnu.org/gnu/tar/tar-$TAR_VERSION.tar.xz" \
    "https://ftp.gnu.org/gnu/tar/tar-$TAR_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/t/tar/tar_$TAR_VERSION+dfsg.orig.tar.xz"
tarball "$SRC/less" \
    "https://www.greenwoodsoftware.com/less/less-$LESS_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/l/less/less_$LESS_VERSION.orig.tar.gz"
tarball "$SRC/nano" \
    "https://www.nano-editor.org/dist/v${NANO_VERSION%%.*}/nano-$NANO_VERSION.tar.xz" \
    "https://ftpmirror.gnu.org/gnu/nano/nano-$NANO_VERSION.tar.xz" \
    "https://ftp.gnu.org/gnu/nano/nano-$NANO_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/n/nano/nano_$NANO_VERSION.orig.tar.xz"
tarball "$SRC/util-linux" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/util-linux/v${UTIL_LINUX_VERSION%.*}/util-linux-$UTIL_LINUX_VERSION.tar.xz" \
    "https://www.kernel.org/pub/linux/utils/util-linux/v${UTIL_LINUX_VERSION%.*}/util-linux-$UTIL_LINUX_VERSION.tar.xz"
tarball "$SRC/e2fsprogs" \
    "https://mirrors.edge.kernel.org/pub/linux/kernel/people/tytso/e2fsprogs/v$E2FSPROGS_VERSION/e2fsprogs-$E2FSPROGS_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/e2fsprogs/e2fsprogs/v$E2FSPROGS_VERSION/e2fsprogs-$E2FSPROGS_VERSION.tar.gz" \
    "http://deb.debian.org/debian/pool/main/e/e2fsprogs/e2fsprogs_$E2FSPROGS_VERSION.orig.tar.gz"
tarball "$SRC/libcap" \
    "https://mirrors.edge.kernel.org/pub/linux/libs/security/linux-privs/libcap2/libcap-$LIBCAP_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/libc/libcap2/libcap2_$LIBCAP_VERSION.orig.tar.xz"
tarball "$SRC/libxcrypt" \
    "https://github.com/besser82/libxcrypt/releases/download/v$LIBXCRYPT_VERSION/libxcrypt-$LIBXCRYPT_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/libx/libxcrypt/libxcrypt_$LIBXCRYPT_VERSION.orig.tar.xz"
tarball "$SRC/expat" \
    "https://github.com/libexpat/libexpat/releases/download/R_$(echo "$EXPAT_VERSION" | tr . _)/expat-$EXPAT_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/expat/expat/$EXPAT_VERSION/expat-$EXPAT_VERSION.tar.xz"
tarball "$SRC/dbus" \
    "https://dbus.freedesktop.org/releases/dbus/dbus-$DBUS_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/d/dbus/dbus_$DBUS_VERSION.orig.tar.xz"
tarball "$SRC/shadow" \
    "https://github.com/shadow-maint/shadow/releases/download/$SHADOW_VERSION/shadow-$SHADOW_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/s/shadow/shadow_$SHADOW_VERSION.orig.tar.xz"
tarball "$SRC/procps" \
    "https://downloads.sourceforge.net/project/procps-ng/Production/procps-ng-$PROCPS_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/p/procps/procps_$PROCPS_VERSION.orig.tar.xz"
tarball "$SRC/iproute2" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/net/iproute2/iproute2-$IPROUTE2_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/i/iproute2/iproute2_$IPROUTE2_VERSION.orig.tar.xz"
tarball "$SRC/kbd" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/kbd/kbd-$KBD_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/k/kbd/kbd_$KBD_VERSION.orig.tar.gz"
tarball "$SRC/sudo" \
    "https://www.sudo.ws/dist/sudo-$SUDO_VERSION.tar.gz" \
    "https://github.com/sudo-project/sudo/releases/download/v$SUDO_VERSION/sudo-$SUDO_VERSION.tar.gz"
tarball "$SRC/zlib" \
    "https://github.com/madler/zlib/releases/download/v$ZLIB_VERSION/zlib-$ZLIB_VERSION.tar.gz" \
    "https://zlib.net/zlib-$ZLIB_VERSION.tar.gz"
tarball "$SRC/openssl" \
    "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" \
    "https://www.openssl.org/source/openssl-$OPENSSL_VERSION.tar.gz"
tarball "$SRC/openssh" \
    "https://cdn.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-$OPENSSH_VERSION.tar.gz" \
    "https://ftp.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-$OPENSSH_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/o/openssh/openssh_$OPENSSH_VERSION.orig.tar.gz"
tarball "$SRC/curl" \
    "https://github.com/curl/curl/releases/download/curl-$(echo "$CURL_VERSION" | tr . _)/curl-$CURL_VERSION.tar.xz" \
    "https://curl.se/download/curl-$CURL_VERSION.tar.xz"
tarball "$SRC/wget" \
    "https://ftpmirror.gnu.org/gnu/wget/wget-$WGET_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/wget/wget-$WGET_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/w/wget/wget_$WGET_VERSION.orig.tar.gz"
tarball "$SRC/inetutils" \
    "https://ftpmirror.gnu.org/gnu/inetutils/inetutils-$INETUTILS_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/inetutils/inetutils-$INETUTILS_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/i/inetutils/inetutils_$INETUTILS_VERSION.orig.tar.gz"

gcrypt() {
    tarball "$SRC/$1" "https://gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://www.gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://mirrors.dotsrc.org/gcrypt/$1/$1-$2.tar.bz2" \
        "https://ftp.heanet.ie/mirrors/ftp.gnupg.org/gcrypt/$1/$1-$2.tar.bz2"
}

if [ ! -f "$SRC/cacert.pem" ]; then
    [ $fetch = 1 ] || { echo "no $SRC/cacert.pem" >&2; exit 1; }
    for url in https://curl.se/ca/cacert.pem \
               https://raw.githubusercontent.com/certifi/python-certifi/master/certifi/cacert.pem; do
        echo "== fetching $url"
        curl -fSL --progress-bar --connect-timeout 30 --max-time 300 -o "$SRC/cacert.pem.new" "$url" &&
            mv "$SRC/cacert.pem.new" "$SRC/cacert.pem" && break
    done
    [ -f "$SRC/cacert.pem" ] || { echo "could not fetch the CA certificates" >&2; exit 1; }
fi

tarball "$SRC/xz" \
    "https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/lzmautils/xz-$XZ_VERSION.tar.xz"
tarball "$SRC/zstd" \
    "https://github.com/facebook/zstd/releases/download/v$ZSTD_VERSION/zstd-$ZSTD_VERSION.tar.gz"
clone "$SRC/libmd" "$LIBMD_VERSION" \
    https://git.hadrons.org/git/libmd.git https://github.com/guillemj/libmd.git
clone "$SRC/dpkg" "$DPKG_VERSION" \
    https://git.dpkg.org/git/dpkg/dpkg.git https://salsa.debian.org/dpkg-team/dpkg.git \
    https://github.com/guillemj/dpkg.git
tarball "$SRC/kmod" \
    "https://www.kernel.org/pub/linux/utils/kernel/kmod/kmod-$KMOD_VERSION.tar.xz" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/kernel/kmod/kmod-$KMOD_VERSION.tar.xz"
tarball "$SRC/bzip2" "https://sourceware.org/pub/bzip2/bzip2-$BZIP2_VERSION.tar.gz"
tarball "$SRC/lz4" "https://github.com/lz4/lz4/releases/download/v$LZ4_VERSION/lz4-$LZ4_VERSION.tar.gz"
clone "$SRC/xxhash" "v$XXHASH_VERSION" https://github.com/Cyan4973/xxHash.git
tarball "$SRC/db" "https://download.oracle.com/berkeley-db/db-$BDB_VERSION.tar.gz" \
    "https://deb.debian.org/debian/pool/main/d/db5.3/db5.3_$BDB_VERSION+dfsg2.orig.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/d/db5.3/db5.3_$BDB_VERSION+dfsg2.orig.tar.xz"
clone "$SRC/triehash" "v$TRIEHASH_VERSION" https://github.com/julian-klode/triehash.git
clone "$SRC/apt" "$APT_VERSION" https://salsa.debian.org/apt-team/apt.git \
    https://github.com/Debian/apt.git

gcrypt() {
    tarball "$SRC/$1" "https://gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://www.gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://mirrors.dotsrc.org/gcrypt/$1/$1-$2.tar.bz2" \
        "https://ftp.heanet.ie/mirrors/ftp.gnupg.org/gcrypt/$1/$1-$2.tar.bz2"
}

gcrypt libgpg-error "$LIBGPG_ERROR_VERSION"
gcrypt libgcrypt "$LIBGCRYPT_VERSION"
gcrypt libassuan "$LIBASSUAN_VERSION"
gcrypt libksba "$LIBKSBA_VERSION"
gcrypt npth "$NPTH_VERSION"
gcrypt gnupg "$GNUPG_VERSION"

for d in libmd dpkg; do
    [ -x "$SRC/$d/configure" ] || (cd "$SRC/$d" && ./autogen) >/dev/null
done

grep -q '^emex64' "$SRC/dpkg/data/cputable" ||
    printf 'emex64\t\tla64\t\t(la64|emex64)\t\t64\tlittle\nemex64e\t\tla64e\t\t(la64e|emex64e)\t\t64\tlittle\n' \
        >> "$SRC/dpkg/data/cputable"

clone "$SRC/2048" "$GAME2048_VERSION" \
    https://github.com/mevdschee/2048.c.git
clone "$SRC/fastfetch" "$FASTFETCH_VERSION" \
    https://github.com/fastfetch-cli/fastfetch.git
tarball "$SRC/htop" \
    "https://github.com/htop-dev/htop/releases/download/$HTOP_VERSION/htop-$HTOP_VERSION.tar.xz"
tarball "$SRC/zsh" \
    "https://www.zsh.org/pub/zsh-$ZSH_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/zsh/zsh/$ZSH_VERSION/zsh-$ZSH_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/z/zsh/zsh_$ZSH_VERSION.orig.tar.xz"

# patching stage

apply "$SRC/linux" "$HERE/patches/linux.patch"
apply "$SRC/glibc" "$HERE/patches/glibc.patch"
apply "$SRC/systemd" "$HERE/patches/systemd.patch"
apply "$SRC/fastfetch" "$HERE/patches/fastfetch.patch"
cp -R "$HERE/overlay/linux/." "$SRC/linux/"
cp -R "$HERE/overlay/glibc/." "$SRC/glibc/"

la64_config_sub() {
    grep -q la64e "$1" && return 0
    awk '
/^case \$cpu-\$vendor in$/ && !done {
    print
    print "\t# emex64 and emex64e are the Emex Labs names of la64 and la64e"
    print "\temex64-unknown)"
    print "\t\tcpu=la64"
    print "\t\tvendor=emexlabs"
    print "\t\t;;"
    print "\temex64e-unknown)"
    print "\t\tcpu=la64e"
    print "\t\tvendor=emexlabs"
    print "\t\t;;"
    print "\temex64-*)"
    print "\t\tcpu=la64"
    print "\t\t;;"
    print "\temex64e-*)"
    print "\t\tcpu=la64e"
    print "\t\t;;"
    done = 1
    next
}
{ print }' "$1" |
    sed -e 's/^\([[:space:]]*| e2k\)\( | emex64\)\{0,1\} \\$/\1 | la64 | la64e \\/' \
        -e 's/| e2k | elxsi\( | emex64\)\{0,1\}\( | emex64e\)\{0,1\} | epiphany \\/| e2k | elxsi | epiphany | la64 | la64e \\/' \
        > "$1.new"
    mv "$1.new" "$1"
    chmod +x "$1"
    if ! grep -q la64e "$1"; then
        cp "$SRC/glibc/scripts/config.sub" "$1"
        chmod +x "$1"
    fi
}

for f in $(find -H "$SRC/ncurses" "$SRC/bash" "$SRC/coreutils" "$SRC/findutils" "$SRC/grep" \
                   "$SRC/sed" "$SRC/diffutils" "$SRC/gzip" "$SRC/tar" "$SRC/less" "$SRC/nano" \
                   "$SRC/util-linux" "$SRC/e2fsprogs" "$SRC/libxcrypt" "$SRC/shadow" "$SRC/procps" \
                   "$SRC/kbd" "$SRC/htop" "$SRC/zsh" "$SRC/expat" "$SRC/openssh" "$SRC/curl" \
                   "$SRC/wget" "$SRC/inetutils" "$SRC/xz" "$SRC/libmd" "$SRC/dpkg" \
                   "$SRC/libgpg-error" "$SRC/libgcrypt" "$SRC/libassuan" "$SRC/libksba" \
                   "$SRC/npth" "$SRC/gnupg" "$SRC/dialog" "$SRC/sudo" "$SRC/libedit" \
                   -maxdepth 3 -name config.sub); do
    la64_config_sub "$f"
    sh "$f" $HOST >/dev/null
done

KHOSTCFLAGS=
if [ "$(uname -s)" != Linux ]; then
    HOSTINC=$BUILD/host-include
    mkdir -p "$HOSTINC"
    cp "$SRC/glibc/elf/elf.h" "$HOST_DIR/byteswap.h" "$HOST_DIR/host-compat.h" "$HOSTINC/"
    KHOSTCFLAGS="-I$HOSTINC -include $HOSTINC/host-compat.h"
fi

echo "== Linux $LINUX_VERSION headers"
mkdir -p "$BUILD/linux"
DEFCONFIG=$HERE/overlay/linux/arch/emex64/configs/emex64_defconfig
cmp -s "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64" || {
    kmake emex64_defconfig >/dev/null
    cp "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64"
}
pkg linux-libc-dev "${LINUX_VERSION#v}${LINUX_LOCALVERSION:-}"
kmake headers >/dev/null

stage linux-libc-dev
(cd "$BUILD/linux/usr/include" && find . -name '*.h' | while read -r h; do
    mkdir -p "$STAGE/usr/include/$(dirname "$h")"
    cp -p "$h" "$STAGE/usr/include/$h"
done)
unstage linux-libc-dev

GCC_ENV="TARGET=$TARGET PREFIX=$GCC_PREFIX SYSROOT=$SYSROOT EMEX64_LLVM=$EMEX64_LLVM JOBS=$JOBS"
if [ ! -x "$GCC_PREFIX/bin/$TARGET-gcc" ] || [ ! -f "$SYSROOT/usr/include/stdio.h" ]; then
    echo "== GCC (stage 1)"
    env $GCC_ENV STAGE=1 "$HERE/../EmexToolchain/gcc/build.sh" $FETCH
fi
PATH=$GCC_PREFIX/bin:$PATH
export PATH

# glibc
pkg glibc "$GLIBC_VERSION"
echo "== glibc $GLIBC_VERSION"

owns glibc usr/include/gnu/stubs.h
owns glibc usr/bin/ld.so
GLIBC_BUILD=$BUILD/glibc
rm -f "$BUILD/.case-test" "$BUILD/.CASE-TEST"
touch "$BUILD/.case-test"
if [ -e "$BUILD/.CASE-TEST" ]; then
    GLIBC_VOLUME=$BUILD/glibc-volume
    if [ ! -f "$BUILD/glibc-volume.sparseimage" ]; then
        hdiutil create -size 16g -type SPARSE -fs "Case-sensitive APFS" \
            -volname emex64-glibc "$BUILD/glibc-volume" >/dev/null
    fi
    if ! mount | grep -q " on $GLIBC_VOLUME "; then
        mkdir -p "$GLIBC_VOLUME"
        hdiutil attach -nobrowse -mountpoint "$GLIBC_VOLUME" \
            "$BUILD/glibc-volume.sparseimage" >/dev/null
    fi
    touch "$GLIBC_VOLUME/.metadata_never_index"
    mdutil -i off "$GLIBC_VOLUME" >/dev/null 2>&1 || true
    GLIBC_BUILD=$GLIBC_VOLUME/build
fi

rm -f "$BUILD/.case-test"
mkdir -p "$GLIBC_BUILD"
if [ ! -f "$GLIBC_BUILD/config.make" ]; then
    (cd "$GLIBC_BUILD" && "$SRC/glibc/configure" --host=$TARGET \
        --build="$(sh "$SRC/glibc/scripts/config.guess")" \
        --prefix=/usr --with-headers="$SYSROOT/usr/include" --enable-kernel=6.18.0 \
        --disable-multi-arch --disable-werror --disable-nscd --disable-profile \
        --disable-build-nscd CC=$TARGET-gcc CXX=false AR=$TARGET-ar RANLIB=$TARGET-ranlib \
        OBJDUMP=$TARGET-objdump OBJCOPY=$TARGET-objcopy NM=$TARGET-nm STRIP=$TARGET-strip \
        READELF=$TARGET-readelf BUILD_CC="$HOSTCC" MAKE="$(command -v "$MAKE")") >/dev/null
fi

GLIBC_SUM=$( (cat "$HERE/patches/glibc.patch"
              find "$HERE/overlay/glibc" -type f | LC_ALL=C sort |
                  while read -r f; do cat "$f"; done) | cksum | cut -d' ' -f1)
if [ ! -f "$SYSROOT/usr/lib/libc.so.6" ] || ! grep -q "	glibc	" "$MANIFESTS/owners" ||
   [ "$(cat "$BUILD/.glibc" 2>/dev/null)" != "$GLIBC_SUM" ]; then
    $MAKE -C "$GLIBC_BUILD" -j "$JOBS" >/dev/null
    $MAKE -C "$GLIBC_BUILD" install install_root="$SYSROOT" LINGUAS= >/dev/null
    echo "$GLIBC_SUM" > "$BUILD/.glibc"
fi

pkg libgcc "$(ls "$GCC_PREFIX/lib/gcc/$TARGET" 2>/dev/null | head -1)"

# GCC stage 2
if [ ! -x "$GCC_PREFIX/bin/$TARGET-g++" ] ||
   [ "$(cat "$BUILD/.gcc-stage2" 2>/dev/null)" != "$GCC_SUM" ]; then
    echo "== GCC (stage 2)"
    env $GCC_ENV STAGE=2 "$HERE/../EmexToolchain/gcc/build.sh" --no-fetch
    echo "$GCC_SUM" > "$BUILD/.gcc-stage2"
fi
for l in libgcc_s.so libgcc_s.so.1 libstdc++.so libstdc++.so.6 libatomic.so libatomic.so.1; do
    for d in "$GCC_PREFIX/$TARGET/lib" "$GCC_PREFIX/$TARGET/lib64"; do
        [ -e "$d/$l" ] && cp -P "$d/$l"* "$SYSROOT/usr/lib/" 2>/dev/null || true
    done
done

# The cross environment for everything else
CC=$TARGET-gcc
CXX=$TARGET-g++
export PKG_CONFIG_SYSROOT_DIR="$SYSROOT"
export PKG_CONFIG_LIBDIR="$SYSROOT/usr/lib/pkgconfig:$SYSROOT/usr/share/pkgconfig"
unset PKG_CONFIG_PATH
BUILD_TRIPLE=$(sh "$SRC/glibc/scripts/config.guess")
XCONF="--host=$HOST --build=$BUILD_TRIPLE --prefix=/usr --sysconfdir=/etc --localstatedir=/var"
XENV="CC=$CC CXX=$CXX AR=$TARGET-ar RANLIB=$TARGET-ranlib STRIP=$TARGET-strip NM=$TARGET-nm OBJDUMP=$TARGET-objdump READELF=$TARGET-readelf CFLAGS=-O2 CXXFLAGS=-O2"

CONFIG_SITE=$BUILD/config.site
cat > "$CONFIG_SITE" <<'EOF'
# la64: the stack grows down (gnulib's c-stack and sigsegv want to know;
# grep doesn't build when they don't)
sv_cv_stack_direction_msg='grows down'
sv_cv_stack_direction=-1
EOF
export CONFIG_SITE
SITE_SUM=$(cksum < "$CONFIG_SITE" | cut -d' ' -f1)

configured() {
    mkdir -p "$BUILD/$1"
    [ -f "$BUILD/$1/.emex64-configured" ] || return 1
    stamp=$(cat "$BUILD/$1/.emex64-configured")
    [ -z "$stamp" ] || [ "$stamp" = "$2" ] || [ "$stamp" = "$SITE_SUM" ]
}

autotools() {
    name=$1
    shift
    envs=
    qenvs=
    while [ $# -gt 0 ] && [ "$1" != -- ]; do
        envs="$envs $1"
        qenvs="$qenvs '$(printf '%s' "$1" | sed "s/'/'\\\\''/g")'"
        shift
    done
    [ $# -gt 0 ] && shift
    case $name in
    bash) pkg_v=$GNU_BASH_VERSION ;;
    *) eval "pkg_v=\${$(printf '%s' "$name" | tr 'a-z-' 'A-Z_')_VERSION:-0}" ;;
    esac
    pkg "$name" "${PKG_VERSION:-$pkg_v}"
    sum=$(echo "$SITE_SUM $XENV $envs $XCONF $*" | cksum | cut -d' ' -f1)
    if ! configured "$name" "$sum"; then
        (cd "$BUILD/$name" &&
            eval "env \$XENV $qenvs \"\$SRC/\$name/configure\" \$XCONF \"\$@\"") >/dev/null
        echo "$sum" > "$BUILD/$name/.emex64-configured"
    fi
    $MAKE -C "$BUILD/$name" -j "$JOBS" >/dev/null
    if once "$name" || [ ! -f "$MANIFESTS/lists/$name" ] ||
       [ -n "$(find "$BUILD/$name" -type f -newer "$BUILD/$name/.emex64-installed" -print -quit)" ]; then
        stage "$name"
        $MAKE -C "$BUILD/$name" ${AUTOTOOLS_INSTALL:-install} DESTDIR="$STAGE" \
            INSTALL="$(command -v install) -c -p" >/dev/null
        unstage "$name"
        installed "$name"
    fi
    find "$SYSROOT/usr/lib" -name '*.la' -delete
}

echo "== ncurses $NCURSES_VERSION"
autotools ncurses -- --with-shared --without-normal --without-debug --without-cxx-binding \
    --without-ada --without-manpages --without-tests --enable-widec --disable-stripping \
    --enable-pc-files --with-pkg-config-libdir=/usr/lib/pkgconfig \
    --with-default-terminfo-dir=/usr/share/terminfo --with-build-cc="$HOSTCC" \
    --disable-mixed-case
for d in "$SYSROOT/usr/share/terminfo"/?; do
    [ -d "$d" ] && [ ! -L "$d" ] || continue
    h=$(printf '%02x' "'$(basename "$d")")
    mkdir -p "$SYSROOT/usr/share/terminfo/$h"
    for e in "$d"/*; do
        if [ -e "$e" ]; then mv -f "$e" "$SYSROOT/usr/share/terminfo/$h/"; fi
    done
    rmdir "$d"
done
for l in ncurses form panel menu tinfo; do
    [ -e "$SYSROOT/usr/lib/lib${l}w.so" ] || continue
    ln -sf "lib${l}w.so" "$SYSROOT/usr/lib/lib$l.so"
    [ -e "$SYSROOT/usr/lib/pkgconfig/${l}w.pc" ] &&
        ln -sf "${l}w.pc" "$SYSROOT/usr/lib/pkgconfig/$l.pc"
done
ln -sf libncursesw.so "$SYSROOT/usr/lib/libcurses.so"

pkg libcap "$LIBCAP_VERSION"
echo "== libcap $LIBCAP_VERSION, libxcrypt $LIBXCRYPT_VERSION"
$MAKE -C "$SRC/libcap/libcap" CROSS_COMPILE=$TARGET- CC=$CC BUILD_CC="$HOSTCC" \
    prefix=/usr lib=lib GOLANG=no PAM_CAP=no PTHREADS=no INDENT= >/dev/null
$MAKE -C "$SRC/libcap/libcap" CROSS_COMPILE=$TARGET- CC=$CC BUILD_CC="$HOSTCC" \
    prefix=/usr lib=lib GOLANG=no PAM_CAP=no PTHREADS=no INDENT= RAISE_SETFCAP=no \
    DESTDIR="$SYSROOT" install >/dev/null
$MAKE -C "$SRC/libcap/progs" CROSS_COMPILE=$TARGET- CC=$CC BUILD_CC="$HOSTCC" \
    prefix=/usr lib=lib GOLANG=no PAM_CAP=no PTHREADS=no INDENT= RAISE_SETFCAP=no \
    DESTDIR="$SYSROOT" install >/dev/null
autotools libxcrypt -- --disable-static --enable-hashes=strong,glibc \
    --enable-obsolete-api=no --disable-failure-tokens --disable-werror

echo "== util-linux $UTIL_LINUX_VERSION"
autotools util-linux -- --bindir=/usr/bin --sbindir=/usr/sbin --libdir=/usr/lib \
    --disable-static --disable-nls --disable-asciidoc \
    --disable-poman --disable-bash-completion --disable-makeinstall-chown \
    --disable-makeinstall-setuid --disable-liblastlog2 --disable-pam-lastlog2 \
    --disable-login --disable-su --disable-runuser --disable-chfn-chsh --disable-newgrp \
    --disable-vipw --disable-nologin --disable-sulogin-emergency-mount \
    --disable-kill --disable-raw --disable-uuidd --disable-lslogins \
    --disable-hardlink --disable-ul --disable-write --disable-wall --disable-mesg \
    --without-systemd --without-udev --without-python --without-readline \
    --without-selinux --without-audit --without-cap-ng --without-libz \
    --without-libmagic --without-econf --without-cryptsetup --without-btrfs \
    --with-ncursesw --without-tinfo \
    --with-systemdsystemunitdir=no --with-tmpfilesdir=no --with-sysusersdir=no
for p in mount umount; do chmod 4755 "$SYSROOT/usr/bin/$p" 2>/dev/null || true; done

echo "== e2fsprogs $E2FSPROGS_VERSION"
autotools e2fsprogs BUILD_CC="$HOSTCC" -- --disable-nls --enable-elf-shlibs \
    --disable-libuuid --disable-libblkid --disable-uuidd --disable-fsck \
    --disable-e2initrd-helper --disable-fuse2fs --disable-imager --disable-defrag \
    --without-libarchive --with-crond-dir=no --with-systemd-unit-dir=no \
    --with-udev-rules-dir=no
$MAKE -C "$BUILD/e2fsprogs" install-libs DESTDIR="$SYSROOT" >/dev/null

echo "== bash $GNU_BASH_VERSION, coreutils $COREUTILS_VERSION, findutils, grep, sed, diffutils, tar, gzip, less"
autotools bash CC_FOR_BUILD="$HOSTCC" bash_cv_sys_named_pipes=present \
    bash_cv_printf_a_format=yes bash_cv_unusable_rtsigs=no bash_cv_getcwd_malloc=yes \
    bash_cv_job_control_missing=present bash_cv_func_sigsetjmp=present \
    bash_cv_dev_fd=standard bash_cv_wexitstatus_offset=8 bash_cv_func_ctype_nonascii=yes \
    -- --without-bash-malloc --with-curses --disable-nls
ln -sf bash "$SYSROOT/usr/bin/sh"
GL="gl_cv_func_getcwd_path_max=yes gl_cv_func_getcwd_abort_bug=no gl_cv_func_working_mktime=yes gl_cv_func_mkdir_trailing_slash_works=yes gl_cv_func_mkdir_trailing_dot_works=yes gl_cv_func_nanosleep=yes gl_cv_func_strerror_r_works=yes gl_cv_func_getgroups_works=yes"
autotools coreutils FORCE_UNSAFE_CONFIGURE=1 $GL -- --disable-nls --without-selinux \
    --without-openssl --disable-libsmack --enable-install-program=arch,hostname \
    --enable-no-install-program=kill,uptime --with-packager=emex64
autotools findutils $GL -- --disable-nls --without-selinux
autotools grep $GL -- --disable-nls --disable-perl-regexp
autotools sed $GL -- --disable-nls --without-selinux
autotools diffutils $GL -- --disable-nls
autotools tar FORCE_UNSAFE_CONFIGURE=1 $GL -- --disable-nls --without-selinux
autotools gzip $GL -- --disable-nls
autotools less -- --with-regex=posix

pkg systemd "$SYSTEMD_VERSION"
echo "== systemd $SYSTEMD_VERSION"
CROSS=$BUILD/meson-cross.txt
cat > "$CROSS" <<CROSSFILE
[binaries]
c = '$GCC_PREFIX/bin/$CC'
cpp = '$GCC_PREFIX/bin/$CXX'
ar = '$EMEX64_LLVM/llvm-ar'
strip = '$EMEX64_LLVM/llvm-strip'
objcopy = '$EMEX64_LLVM/llvm-objcopy'
pkg-config = 'pkg-config'

[properties]
sys_root = '$SYSROOT'
pkg_config_libdir = '$PKG_CONFIG_LIBDIR'

[host_machine]
system = 'linux'
cpu_family = 'la64'
cpu = 'la64e'
endian = 'little'
CROSSFILE
if [ ! -f "$BUILD/systemd/build.ninja" ]; then
    "$MESON" setup "$BUILD/systemd" "$SRC/systemd" --cross-file "$CROSS" \
        --prefix=/usr --libdir=lib --sysconfdir=/etc --localstatedir=/var --buildtype=release \
        -Dmode=release -Dtests=false -Dinstall-tests=false -Dman=disabled -Dhtml=disabled \
        -Dtranslations=false -Dlink-udev-shared=true -Dlink-systemctl-shared=true \
        -Dseccomp=disabled -Dselinux=disabled -Dapparmor=disabled -Dpam=disabled \
        -Dacl=disabled -Daudit=disabled -Dkmod=disabled -Dmicrohttpd=disabled \
        -Dlibcryptsetup=disabled -Dlibcurl=disabled -Didn=false -Dlibidn2=disabled \
        -Dlibidn=disabled -Dlibiptc=disabled -Dqrencode=disabled -Dgcrypt=disabled \
        -Dgnutls=disabled -Dopenssl=disabled -Dp11kit=disabled -Dlibfido2=disabled \
        -Dtpm2=disabled -Delfutils=disabled -Dzlib=disabled -Dbzip2=disabled \
        -Dxz=disabled -Dlz4=disabled -Dzstd=disabled -Dxkbcommon=disabled \
        -Dpcre2=disabled -Dglib=disabled -Ddbus=disabled -Dbpf-framework=disabled \
        -Dpasswdqc=disabled -Dpwquality=disabled -Dblkid=enabled -Dfdisk=enabled \
        -Dlibcryptsetup-plugins=disabled -Dpolkit=disabled -Defi=false -Dbootloader=disabled \
        -Dukify=disabled -Dhomed=disabled -Dimportd=disabled -Dportabled=false \
        -Dremote=disabled -Dnetworkd=true -Dresolve=false -Dtimesyncd=true \
        -Dmachined=true -Dnspawn=enabled -Dvmspawn=disabled -Dstoragetm=false \
        -Dfirstboot=true -Drepart=disabled -Dsysupdate=disabled -Dcoredump=true \
        -Dpstore=false -Doomd=false -Dlogind=true -Dhostnamed=true -Dlocaled=true \
        -Dtimedated=true -Dhwdb=true -Drfkill=false -Dbacklight=false -Dbinfmt=false \
        -Dquotacheck=false -Dsmack=false -Dutmp=true -Dsysusers=true -Dtmpfiles=true \
        -Dvconsole=true -Ddefault-kill-user-processes=false \
        -Dsplit-bin=false -Dkernel-install=false -Danalyze=false \
        -Dsbat-distro= -Dfallback-hostname=localhost \
        -Dloadkeys-path=/usr/bin/loadkeys -Dsetfont-path=/usr/bin/setfont \
        -Dsulogin-path=/usr/sbin/sulogin -Dmount-path=/usr/bin/mount \
        -Dumount-path=/usr/bin/umount >/dev/null
fi

"$MESON" configure "$BUILD/systemd" -Dfallback-hostname=localhost \
    -Dmachined=true -Dnspawn=enabled \
    -Dnetworkd=true -Dtimesyncd=true -Dcoredump=true \
    -Dbashcompletiondir=/usr/share/bash-completion/completions \
    -Dzshcompletiondir=/usr/share/zsh/site-functions >/dev/null
stray=${SYSROOT#/}
rm -rf "$SYSROOT/${stray%%/*}"
"$NINJA" -C "$BUILD/systemd" -j "$JOBS" >/dev/null
stage systemd
DESTDIR="$STAGE" "$MESON" install -C "$BUILD/systemd" --no-rebuild --quiet >/dev/null
unstage systemd

echo "== expat $EXPAT_VERSION, D-Bus $DBUS_VERSION"
autotools expat -- --disable-static --without-docbook --without-examples \
    --without-tests --without-xmlwf
pkg dbus "$DBUS_VERSION"
if [ ! -f "$BUILD/dbus/build.ninja" ]; then
    "$MESON" setup "$BUILD/dbus" "$SRC/dbus" --cross-file "$CROSS" \
        --prefix=/usr --libdir=lib --sysconfdir=/etc --localstatedir=/var --buildtype=release \
        -Dsystemd=enabled -Dsystemd_system_unitdir=/usr/lib/systemd/system \
        -Dsystemd_user_unitdir=/usr/lib/systemd/user -Druntime_dir=/run \
        -Dsystem_socket=/run/dbus/system_bus_socket -Dsession_socket_dir=/tmp \
        -Dmodular_tests=disabled -Dinstalled_tests=false -Dintrusive_tests=false \
        -Dx11_autolaunch=disabled -Dxml_docs=disabled -Ddoxygen_docs=disabled \
        -Dducktype_docs=disabled -Dqt_help=disabled -Dselinux=disabled \
        -Dapparmor=disabled -Dlibaudit=disabled -Dlaunchd=disabled -Dkqueue=disabled \
        -Dvalgrind=disabled -Depoll=enabled -Dinotify=enabled -Dchecks=false \
        -Drelocation=disabled >/dev/null
fi
"$NINJA" -C "$BUILD/dbus" -j "$JOBS" >/dev/null
stage dbus
DESTDIR="$STAGE" "$MESON" install -C "$BUILD/dbus" --no-rebuild --quiet >/dev/null
unstage dbus

echo "== shadow $SHADOW_VERSION, procps-ng $PROCPS_VERSION, kbd $KBD_VERSION, iproute2 $IPROUTE2_VERSION"
autotools shadow -- --disable-nls --disable-man --without-libpam --without-selinux --without-audit --without-acl --without-attr --without-tcb --without-nscd --without-sssd --without-libbsd --with-group-name-max-length=32 --with-su --disable-subordinate-ids --enable-logind

for setting in "HOME_MODE 0700" "ENCRYPT_METHOD SHA512"; do
    key=${setting%% *}
    if ! grep -q "^$setting\$" "$SYSROOT/etc/login.defs"; then
        sed "s/^#\{0,1\}$key[[:space:]].*/$setting/" "$SYSROOT/etc/login.defs" > "$SYSROOT/etc/login.defs.new"
        grep -q "^$setting\$" "$SYSROOT/etc/login.defs.new" || echo "$setting" >> "$SYSROOT/etc/login.defs.new"
        mv "$SYSROOT/etc/login.defs.new" "$SYSROOT/etc/login.defs"
    fi
done

autotools procps -- --disable-nls --without-systemd --with-ncurses --disable-pidwait --disable-static
autotools kbd -- --disable-nls --disable-vlock --disable-tests --disable-libkeymap --disable-optional-progs

pkg iproute2 "$IPROUTE2_VERSION"
if [ ! -f "$BUILD/iproute2/.emex64-built" ]; then
    rm -rf "$BUILD/iproute2"
    cp -R "$SRC/iproute2" "$BUILD/iproute2"
    (cd "$BUILD/iproute2" && CC=$CC AR=$TARGET-ar PKG_CONFIG=pkg-config ./configure --prefix=/usr --libdir=/usr/lib) >/dev/null
    $MAKE -C "$BUILD/iproute2" CC=$CC AR=$TARGET-ar HOSTCC="$HOSTCC" SUBDIRS="lib ip misc" -j "$JOBS" >/dev/null
    touch "$BUILD/iproute2/.emex64-built"
fi
install -m 755 "$BUILD/iproute2/ip/ip" "$BUILD/iproute2/misc/ss" "$SYSROOT/usr/sbin/"

echo "== sudo $SUDO_VERSION"
AUTOTOOLS_INSTALL="install INSTALL_OWNER="
autotools sudo -- --libexecdir=/usr/lib --disable-nls --without-pam --without-sendmail --without-selinux --without-apparmor --without-sssd --disable-log-server --with-editor=/usr/bin/nano --with-env-editor --with-rundir=/run/sudo --with-vardir=/var/lib/sudo --enable-tmpfiles.d=/usr/lib/tmpfiles.d
AUTOTOOLS_INSTALL=install
mkdir -p "$SYSROOT/etc/sudoers.d"
cat > "$BUILD/sudoers.shira" <<'EOF'
# the sudo group: the administrators
%sudo ALL=(ALL:ALL) ALL
EOF
cmp -s "$BUILD/sudoers.shira" "$SYSROOT/etc/sudoers.d/shira" ||
    cp "$BUILD/sudoers.shira" "$SYSROOT/etc/sudoers.d/shira"
owns sudo etc/sudoers.d/shira

echo "== zlib $ZLIB_VERSION, OpenSSL $OPENSSL_VERSION, OpenSSH $OPENSSH_VERSION, curl $CURL_VERSION, wget $WGET_VERSION, inetutils $INETUTILS_VERSION"
pkg zlib "$ZLIB_VERSION"
if [ ! -f "$BUILD/zlib/.emex64-built" ]; then
    rm -rf "$BUILD/zlib"
    cp -R "$SRC/zlib" "$BUILD/zlib"
    (cd "$BUILD/zlib" && CHOST=$TARGET CC=$CC AR=$TARGET-ar RANLIB=$TARGET-ranlib CFLAGS=-O2 \
        ./configure --prefix=/usr --libdir=/usr/lib --shared) >/dev/null
    $MAKE -C "$BUILD/zlib" -j "$JOBS" >/dev/null
    touch "$BUILD/zlib/.emex64-built"
fi
if once zlib; then
    $MAKE -C "$BUILD/zlib" install DESTDIR="$SYSROOT" >/dev/null
    installed zlib
fi
pkg openssl "$OPENSSL_VERSION"
if [ ! -f "$BUILD/openssl/.emex64-built" ]; then
    rm -rf "$BUILD/openssl"
    mkdir -p "$BUILD/openssl"
    (cd "$BUILD/openssl" && CC=$CC AR=$TARGET-ar RANLIB=$TARGET-ranlib perl "$SRC/openssl/Configure" \
        linux-generic64 no-asm shared zlib no-tests no-docs --prefix=/usr --libdir=lib \
        --openssldir=/etc/ssl -O2) >/dev/null
    $MAKE -C "$BUILD/openssl" -j "$JOBS" build_sw >/dev/null
    touch "$BUILD/openssl/.emex64-built"
fi
if once openssl || [ ! -f "$MANIFESTS/lists/openssl" ]; then
    stage openssl
    $MAKE -C "$BUILD/openssl" install_sw install_ssldirs DESTDIR="$STAGE" >/dev/null
    unstage openssl
    installed openssl
fi
mkdir -p "$SYSROOT/etc/ssl/certs"
cp "$SRC/cacert.pem" "$SYSROOT/etc/ssl/cert.pem"
ln -sf ../cert.pem "$SYSROOT/etc/ssl/certs/ca-certificates.crt"

AUTOTOOLS_INSTALL=install-nokeys
autotools openssh -- --sysconfdir=/etc/ssh --libexecdir=/usr/lib/ssh --with-pid-dir=/run --with-privsep-path=/var/empty --with-privsep-user=sshd --without-pam --disable-strip --disable-lastlog --disable-wtmp --disable-wtmpx --with-default-path=/usr/local/bin:/usr/bin --with-superuser-path=/usr/local/bin:/usr/bin
AUTOTOOLS_INSTALL=install

cmp -s "$HERE/rootfs-gnu/etc/ssh/sshd_config" "$SYSROOT/etc/ssh/sshd_config" ||
    cp "$HERE/rootfs-gnu/etc/ssh/sshd_config" "$SYSROOT/etc/ssh/sshd_config"
mkdir -p "$SYSROOT/usr/lib/systemd/system"
cmp -s "$HERE/packages/openssh/sshd.service" "$SYSROOT/usr/lib/systemd/system/sshd.service" ||
    cp "$HERE/packages/openssh/sshd.service" "$SYSROOT/usr/lib/systemd/system/sshd.service"
owns openssh usr/lib/systemd/system/sshd.service
autotools curl -- --with-openssl --with-zlib --with-ca-bundle=/etc/ssl/cert.pem --without-libpsl --without-brotli --without-zstd --without-nghttp2 --without-libidn2 --without-libssh2 --without-librtmp --disable-ldap --disable-ldaps --disable-manual --disable-docs --disable-static
autotools wget $GL -- --disable-nls --with-ssl=openssl --without-libpsl --disable-iri --without-libidn --disable-pcre --disable-pcre2 --without-libuuid --without-metalink --disable-rpath
autotools inetutils $GL CPPFLAGS=-DHAVE_TERMCAP_TGETENT=1 -- --disable-servers --disable-rcp --disable-rexec --disable-rlogin --disable-rsh --disable-talk --disable-hostname --disable-logger --without-wrap --without-pam --without-shishi --without-krb4 --without-krb5 --with-path-procnet-dev=/proc/net/dev

echo "== xz $XZ_VERSION, zstd $ZSTD_VERSION, libmd $LIBMD_VERSION, dpkg $DPKG_VERSION"
autotools xz -- --disable-nls --disable-doc --disable-static
pkg zstd "$ZSTD_VERSION"
if [ ! -f "$BUILD/zstd/.emex64-built" ]; then
    rm -rf "$BUILD/zstd"
    cp -R "$SRC/zstd" "$BUILD/zstd"
    $MAKE -C "$BUILD/zstd/lib" -j "$JOBS" CC=$CC AR=$TARGET-ar UNAME=Linux PREFIX=/usr LIBDIR=/usr/lib libzstd libzstd.pc >/dev/null
    $MAKE -C "$BUILD/zstd/programs" -j "$JOBS" CC=$CC AR=$TARGET-ar UNAME=Linux HAVE_ZLIB=0 HAVE_LZMA=0 HAVE_LZ4=0 zstd >/dev/null
    touch "$BUILD/zstd/.emex64-built"
fi
if once zstd; then
    $MAKE -C "$BUILD/zstd/lib" UNAME=Linux PREFIX=/usr LIBDIR=/usr/lib DESTDIR="$SYSROOT" \
        install-shared install-includes install-pc >/dev/null
    installed zstd
fi
install -m 755 "$BUILD/zstd/programs/zstd" "$SYSROOT/usr/bin/zstd"
for l in unzstd zstdcat; do
    ln -sf zstd "$SYSROOT/usr/bin/$l"
done
autotools libmd --
GNUNAMES=$BUILD/gnu-names
mkdir -p "$GNUNAMES"
for p in tar patch; do
    if command -v "g$p" >/dev/null 2>&1; then
        printf '#!/bin/sh\nexec g%s "$@"\n' "$p" > "$GNUNAMES/$p"
        chmod +x "$GNUNAMES/$p"
    elif ! "$p" --version 2>/dev/null | grep -q "^GNU $p"; then
        printf '#!/bin/sh\ncase "$1" in --version) echo "GNU %s, as on the emex64 system";; *) exec %s "$@";; esac\n' "$p" "$(command -v "$p")" > "$GNUNAMES/$p"
        chmod +x "$GNUNAMES/$p"
    else
        rm -f "$GNUNAMES/$p"
    fi
done

(PATH=$GNUNAMES:$PATH
 export PATH
 autotools dpkg "CPPFLAGS=-include stdlib.h" TAR=tar PATCH=patch -- \
    --disable-nls --disable-dselect \
    --disable-devel-docs --with-libz --with-liblzma --with-libzstd --without-libbz2 \
    --without-libselinux --with-perllibdir=/usr/share/perl5)

pkg kmod "$KMOD_VERSION"
echo "== kmod $KMOD_VERSION"
if [ ! -f "$BUILD/kmod/build.ninja" ]; then
    "$MESON" setup "$BUILD/kmod" "$SRC/kmod" --cross-file "$CROSS" \
        --prefix=/usr --libdir=lib --sbindir=bin --sysconfdir=/etc --buildtype=release \
        -Dmanpages=false -Ddocs=false -Dbuild-tests=false -Dzstd=enabled -Dxz=enabled \
        -Dzlib=enabled -Dopenssl=enabled -Dbashcompletiondir=no -Dfishcompletiondir=no \
        -Dzshcompletiondir=no >/dev/null
fi
"$NINJA" -C "$BUILD/kmod" -j "$JOBS" >/dev/null
stage kmod
DESTDIR="$STAGE" "$MESON" install -C "$BUILD/kmod" --no-rebuild --quiet >/dev/null
unstage kmod

echo "== bzip2 $BZIP2_VERSION, lz4 $LZ4_VERSION, xxHash $XXHASH_VERSION, Berkeley DB $BDB_VERSION, APT $APT_VERSION"
pkg bzip2 "$BZIP2_VERSION"
if [ ! -f "$BUILD/bzip2/.emex64-built" ]; then
    rm -rf "$BUILD/bzip2"
    cp -R "$SRC/bzip2" "$BUILD/bzip2"
    $MAKE -C "$BUILD/bzip2" -f Makefile-libbz2_so CC=$CC >/dev/null
    touch "$BUILD/bzip2/.emex64-built"
fi
cmp -s "$SRC/bzip2/bzlib.h" "$SYSROOT/usr/include/bzlib.h" ||
    install -m 644 "$SRC/bzip2/bzlib.h" "$SYSROOT/usr/include/bzlib.h"
owns bzip2 usr/include/bzlib.h
install -m 755 "$BUILD/bzip2/libbz2.so.$BZIP2_VERSION" "$SYSROOT/usr/lib/"
for l in libbz2.so.1.0 libbz2.so.1 libbz2.so; do
    ln -sf "libbz2.so.$BZIP2_VERSION" "$SYSROOT/usr/lib/$l"
done
install -m 755 "$BUILD/bzip2/bzip2-shared" "$SYSROOT/usr/bin/bzip2"
for l in bunzip2 bzcat; do
    ln -sf bzip2 "$SYSROOT/usr/bin/$l"
done
pkg lz4 "$LZ4_VERSION"
if [ ! -f "$BUILD/lz4/.emex64-built" ]; then
    rm -rf "$BUILD/lz4"
    cp -R "$SRC/lz4" "$BUILD/lz4"
    $MAKE -C "$BUILD/lz4/lib" -j "$JOBS" CC=$CC AR=$TARGET-ar TARGET_OS=Linux \
        PREFIX=/usr LIBDIR=/usr/lib lib liblz4.pc >/dev/null
    touch "$BUILD/lz4/.emex64-built"
fi
if once lz4; then
    $MAKE -C "$BUILD/lz4/lib" CC=$CC AR=$TARGET-ar TARGET_OS=Linux PREFIX=/usr LIBDIR=/usr/lib \
        DESTDIR="$SYSROOT" BUILD_STATIC=no install >/dev/null
    installed lz4
fi
pkg xxhash "$XXHASH_VERSION"
if [ ! -f "$BUILD/xxhash/.emex64-built" ]; then
    rm -rf "$BUILD/xxhash"
    cp -R "$SRC/xxhash" "$BUILD/xxhash"
    $MAKE -C "$BUILD/xxhash" -j "$JOBS" CC=$CC AR=$TARGET-ar UNAME=Linux PREFIX=/usr \
        LIBDIR=/usr/lib libxxhash libxxhash.pc >/dev/null
    touch "$BUILD/xxhash/.emex64-built"
fi
if once xxhash; then
    $MAKE -C "$BUILD/xxhash" CC=$CC AR=$TARGET-ar UNAME=Linux PREFIX=/usr LIBDIR=/usr/lib \
        DESTDIR="$SYSROOT" install_libxxhash install_libxxhash.includes install_libxxhash.pc >/dev/null
    installed xxhash
fi
pkg db "$BDB_VERSION"
cp "$SRC/dpkg/build-aux/config.sub" "$SRC/dpkg/build-aux/config.guess" "$SRC/db/dist/"
grep -q __atomic_compare_exchange_db "$SRC/db/src/dbinc/atomic.h" ||
    perl -pi -e 's/__atomic_compare_exchange\b/__atomic_compare_exchange_db/g' \
        "$SRC/db/src/dbinc/atomic.h"
BDB_OPTS="--disable-static --enable-shared --disable-java --disable-tcl --disable-cxx
          --with-mutex=POSIX/pthreads/library"
BDB_SUM=$(echo "$SITE_SUM $XENV $XCONF $BDB_OPTS" | cksum | cut -d' ' -f1)
if ! configured db "$BDB_SUM"; then
    (cd "$BUILD/db" && env $XENV "CFLAGS=-O2 -std=gnu17 -fpermissive" \
        "$SRC/db/dist/configure" $XCONF $BDB_OPTS) >/dev/null
    echo "$BDB_SUM" > "$BUILD/db/.emex64-configured"
fi
$MAKE -C "$BUILD/db" -j "$JOBS" >/dev/null
$MAKE -C "$BUILD/db" install_include install_lib DESTDIR="$SYSROOT" >/dev/null
find "$SYSROOT/usr/lib" -name '*.la' -delete

pkg apt "$APT_VERSION"
if [ ! -f "$BUILD/apt/CMakeCache.txt" ]; then
    "$CMAKE" -S "$SRC/apt" -B "$BUILD/apt" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=la64e \
        -DCMAKE_C_COMPILER="$GCC_PREFIX/bin/$CC" -DCMAKE_CXX_COMPILER="$GCC_PREFIX/bin/$CXX" \
        -DCMAKE_AR="$EMEX64_LLVM/llvm-ar" -DCMAKE_RANLIB="$EMEX64_LLVM/llvm-ranlib" \
        -DCMAKE_STRIP="$EMEX64_LLVM/llvm-strip" \
        -DCMAKE_FIND_ROOT_PATH="$SYSROOT" -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
        -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
        -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_SYSCONFDIR=/etc \
        -DCMAKE_INSTALL_LOCALSTATEDIR=/var -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_INSTALL_LIBEXECDIR=lib \
        -DTRIEHASH_EXECUTABLE="$SRC/triehash/triehash.pl" -DDPKG_DATADIR=/usr/share/dpkg \
        -DCOMMON_ARCH=emex64e -DROOT_GROUP=root -DCURRENT_VENDOR=debian \
        -DUSE_NLS=OFF -DWITH_DOC=OFF -DWITH_TESTS=OFF \
        -DCMAKE_DISABLE_FIND_PACKAGE_Systemd=ON -DCMAKE_DISABLE_FIND_PACKAGE_Udev=ON \
        -DCMAKE_DISABLE_FIND_PACKAGE_SECCOMP=ON >/dev/null
fi
"$CMAKE" --build "$BUILD/apt" -j "$JOBS" >/dev/null
stage apt
CMAKE_INSTALL_ALWAYS=1 DESTDIR="$STAGE" "$CMAKE" --install "$BUILD/apt" >/dev/null
unstage apt

echo "== GnuPG $GNUPG_VERSION (libgpg-error $LIBGPG_ERROR_VERSION, libgcrypt $LIBGCRYPT_VERSION, libassuan $LIBASSUAN_VERSION, libksba $LIBKSBA_VERSION, nPth $NPTH_VERSION)"
GPGRT="GPGRT_CONFIG=$SYSROOT/usr/bin/gpgrt-config"
autotools libgpg-error -- --disable-nls --disable-doc --disable-tests --disable-static
autotools npth -- --disable-static
autotools libgcrypt "$GPGRT" -- --disable-asm --disable-doc --disable-static
autotools libassuan "$GPGRT" -- --disable-doc --disable-static
autotools libksba "$GPGRT" -- --disable-doc --disable-static
autotools gnupg "$GPGRT" -- --disable-nls --disable-doc --disable-tests \
    --disable-gpgsm --disable-scdaemon --disable-dirmngr --disable-keyboxd \
    --disable-tpm2d --disable-card-support --disable-ccid-driver \
    --disable-wks-tools --disable-ldap --disable-sqlite \
    --disable-ntbtls --disable-gnutls --disable-photo-viewers \
    --without-readline

echo "== nano $NANO_VERSION, htop $HTOP_VERSION, zsh $ZSH_VERSION, 2048, xxd, fastfetch $FASTFETCH_VERSION"
autotools nano -- --disable-nls --disable-libmagic --enable-utf8
autotools dialog NCURSES_CONFIG=none -- --with-ncursesw --disable-nls --disable-rpath-hack
# libedit: the line editor of lldb's prompt (history, the arrow keys, tab)
autotools libedit -- --disable-static --disable-examples --enable-widec
mkdir -p "$SYSROOT/usr/share/nano"
cp "$HERE/../EmexToolchain/emex64.nanorc" "$SYSROOT/usr/share/nano/"

autotools htop -- --enable-unicode --disable-sensors --enable-capabilities --disable-delayacct --disable-hwloc --disable-unwind
autotools zsh "CFLAGS=-O2 -std=gnu17 -fpermissive" -- --enable-etcdir=/etc --with-tcsetpgrp --with-term-lib=ncursesw --enable-multibyte --disable-gdbm --disable-pcre --disable-cap

pkg 2048 "${GAME2048_VERSION#v}"
mkdir -p "$BUILD/2048"
$CC -O2 -std=c99 -o "$SYSROOT/usr/bin/2048" "$SRC/2048/2048.c"
pkg fastfetch "$FASTFETCH_VERSION"
grep -q '"hyfetch"' "$SRC/fastfetch/src/detection/terminalshell/terminalshell_linux.c" ||
    perl -0pi -e 's/(ffStrbufEqualS\(&result->processName, "flashfetch"\) \|\|)/$1\n                ffStrbufEqualS(&result->processName, "hyfetch") ||/' \
        "$SRC/fastfetch/src/detection/terminalshell/terminalshell_linux.c"
if [ ! -f "$BUILD/fastfetch/CMakeCache.txt" ]; then
    FFOPTS=
    for o in $(sed -n 's/^ *\(cmake_dependent_\)\{0,1\}option(\(ENABLE_[A-Z0-9_]*\).*/\2/p' \
               "$SRC/fastfetch/CMakeLists.txt"); do
        case $o in
        ENABLE_THREADS|ENABLE_WORDEXP|ENABLE_WCWIDTH) FFOPTS="$FFOPTS -D$o=ON" ;;
        *) FFOPTS="$FFOPTS -D$o=OFF" ;;
        esac
    done
    "$CMAKE" -S "$SRC/fastfetch" -B "$BUILD/fastfetch" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=la64e \
        -DCMAKE_C_COMPILER="$GCC_PREFIX/bin/$CC" -DCMAKE_AR="$EMEX64_LLVM/llvm-ar" \
        -DCMAKE_RANLIB="$EMEX64_LLVM/llvm-ranlib" -DCMAKE_STRIP="$EMEX64_LLVM/llvm-strip" \
        -DCMAKE_FIND_ROOT_PATH="$SYSROOT" -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
        -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
        -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
        -DBUILD_FLASHFETCH=OFF -DBUILD_TESTS=OFF -DSET_TWEAK=OFF \
        -DINSTALL_LICENSE=OFF $FFOPTS >/dev/null
fi
"$CMAKE" --build "$BUILD/fastfetch" -j "$JOBS" --target fastfetch >/dev/null
cp "$BUILD/fastfetch/fastfetch" "$SYSROOT/usr/bin/fastfetch"

pkg_close

# llvm later (placeholder)
# gcc later (placeholder)

# other packages with recipes
recipe_order() {
    for recipe in "$HERE"/packages/*/recipe; do
        [ -f "$recipe" ] || continue
        name=$(basename "$(dirname "$recipe")")
        echo "$name $name"
        for need in $(sed -n 's/^needs="\{0,1\}\([^"]*\)"\{0,1\}$/\1/p' "$recipe"); do
            [ -f "$HERE/packages/$need/recipe" ] && echo "$need $name"
        done
    done | tsort
}
for name in $(recipe_order); do
    recipe=$HERE/packages/$name/recipe
    version=0
    needs=
    fetch() { :; }
    build() { :; }
    . "$recipe"
    echo "== $name $version"
    fetch
    if [ -d "$SRC/$name" ]; then
        for f in $(find -H "$SRC/$name" -maxdepth 3 -name config.sub); do
            if ! grep -q 'cpu-\$vendor in' "$f" && [ -f "$SRC/automake/lib/config.sub" ]; then
                cp "$SRC/automake/lib/config.sub" "$f"
                if [ -f "$(dirname "$f")/config.guess" ]; then
                    cp "$SRC/automake/lib/config.guess" "$(dirname "$f")/config.guess"
                fi
            fi
            la64_config_sub "$f"
        done
    fi
    pkg "$name" "$version"
    set +e
    (set -e; PKG_VERSION=$version; build) > "$BUILD/$name.log" 2>&1
    status=$?
    set -e
    pkg_close
    if [ $status != 0 ]; then
        echo "== $name did not build: $BUILD/$name.log" >&2
        awk -F'\t' -v pkg="$name" '$2 != pkg' "$MANIFESTS/owners" > "$MANIFESTS/owners.new"
        mv "$MANIFESTS/owners.new" "$MANIFESTS/owners"
    fi
done

echo "== Linux $LINUX_VERSION"
configure_recovery_kernel
kmake -j "$JOBS" vmlinux modules >/dev/null
kmake Image >/dev/null
KERNEL_RELEASE=$(cat "$BUILD/linux/include/config/kernel.release")
LINUX_PACKAGE_VERSION=${LINUX_VERSION#v}${LINUX_LOCALVERSION:-}
KIMAGE=linux-image-$KERNEL_RELEASE
KPKG=$BUILD/linux-image
rm -rf "$KPKG"
mkdir -p "$KPKG/DEBIAN" "$KPKG/boot" "$KPKG/usr"
cp "$BUILD/linux/arch/emex64/boot/Image" "$KPKG/boot/vmlinuz-$KERNEL_RELEASE"
cp "$BUILD/linux/System.map" "$KPKG/boot/System.map-$KERNEL_RELEASE"
cp "$BUILD/linux/.config" "$KPKG/boot/config-$KERNEL_RELEASE"
kmake INSTALL_MOD_PATH="$KPKG/usr" INSTALL_MOD_STRIP=1 DEPMOD=true modules_install >/dev/null
cat > "$KPKG/DEBIAN/control" <<EOF
Package: $KIMAGE
Version: $LINUX_PACKAGE_VERSION
Architecture: emex64e
Maintainer: emexLabs <apt@emexlabs.org>
Section: kernel
Priority: optional
Provides: linux-image
Depends: kmod
$ISA_PRE_DEPENDS
Description: Linux $KERNEL_RELEASE for emex64
 The kernel (/boot/vmlinuz-$KERNEL_RELEASE, a UEFI application) and its
 modules. It runs after the next reboot; the kernel that was installed
 before stays, GRUB's menu has it under the advanced options.
EOF
KERNEL_DEPMOD_LISTS="modules.alias modules.alias.bin modules.builtin.alias.bin modules.builtin.bin modules.dep modules.dep.bin modules.devname modules.softdep modules.symbols modules.symbols.bin modules.weakdep"
kernel_script() {
    sed -e "s|@RELEASE@|$KERNEL_RELEASE|g" -e "s|@LISTS@|$KERNEL_DEPMOD_LISTS|g" > "$KPKG/DEBIAN/$1"
    chmod 755 "$KPKG/DEBIAN/$1"
}
kernel_script postinst <<'EOF'
#!/bin/sh
set -e
release=@RELEASE@
image=/boot/vmlinuz-$release

# what other packages want done when a kernel comes: their scripts in
# /etc/kernel/postinst.d (update-grub is one), each with the kernel's
# release and its file
run_hooks() {
    [ -d "$1" ] || return 0
    for hook in "$1"/*; do
        if [ -f "$hook" ] && [ -x "$hook" ]; then
            "$hook" "$release" "$image"
        fi
    done
}

if [ "$1" = configure ]; then
    if command -v depmod >/dev/null 2>&1; then
        depmod -a "$release"
    fi
    for old in /usr/lib/modules/*; do
        [ -d "$old" ] && [ "$old" != "/usr/lib/modules/$release" ] || continue
        [ -e "$old/kernel" ] || [ -e "$old/modules.order" ] && continue
        for list in @LISTS@; do
            rm -f "$old/$list"
        done
        rmdir "$old" 2>/dev/null || true
    done

    # /vmlinuz is the kernel that was installed last, /vmlinuz.old the one before
    current=$(readlink /vmlinuz 2>/dev/null || true)
    if [ "$current" != "boot/vmlinuz-$release" ]; then
        if [ -n "$current" ] && [ -e "/$current" ]; then
            ln -sfn "$current" /vmlinuz.old
        fi
        ln -sfn "boot/vmlinuz-$release" /vmlinuz
    fi

    run_hooks /etc/kernel/postinst.d

    if [ "$(uname -r)" != "$release" ]; then
        echo "Linux $release is installed: it runs after the next reboot"
    fi
fi
exit 0
EOF
kernel_script prerm <<'EOF'
#!/bin/sh
set -e
for list in @LISTS@; do
    rm -f "/usr/lib/modules/@RELEASE@/$list"
done
exit 0
EOF
kernel_script postrm <<'EOF'
#!/bin/sh
set -e
release=@RELEASE@
image=/boot/vmlinuz-$release

run_hooks() {
    [ -d "$1" ] || return 0
    for hook in "$1"/*; do
        if [ -f "$hook" ] && [ -x "$hook" ]; then
            "$hook" "$release" "$image"
        fi
    done
}

if [ "$1" = remove ]; then
    # the links in / go on to a kernel that is still there
    if [ "$(readlink /vmlinuz.old 2>/dev/null || true)" = "boot/vmlinuz-$release" ]; then
        rm -f /vmlinuz.old
    fi
    if [ "$(readlink /vmlinuz 2>/dev/null || true)" = "boot/vmlinuz-$release" ]; then
        rm -f /vmlinuz
        old=$(readlink /vmlinuz.old 2>/dev/null || true)
        if [ -n "$old" ] && [ -e "/$old" ]; then
            mv /vmlinuz.old /vmlinuz
        else
            rm -f /vmlinuz.old
            newest=$(ls /boot/vmlinuz-* 2>/dev/null | sort -V | tail -n 1)
            if [ -n "$newest" ]; then
                ln -sfn "${newest#/}" /vmlinuz
            fi
        fi
    fi

    run_hooks /etc/kernel/postrm.d
fi
exit 0
EOF
mkdir -p "$HERE/debs"
rm -f "$HERE"/debs/linux-image-*.deb "$HERE"/debs/linux-lts_*.deb
"$PYTHON" "$HERE/host/mkdeb.py" "$KPKG" "$HERE/debs/${KIMAGE}_${LINUX_PACKAGE_VERSION}_emex64e.deb"
KMETA=$BUILD/linux-image-meta
rm -rf "$KMETA"
mkdir -p "$KMETA/DEBIAN"
cat > "$KMETA/DEBIAN/control" <<EOF
Package: linux-image-emex64
Version: $LINUX_PACKAGE_VERSION
Architecture: emex64e
Maintainer: emexLabs <apt@emexlabs.org>
Section: kernel
Priority: optional
Depends: $KIMAGE (= $LINUX_PACKAGE_VERSION)
Description: Linux for emex64 (the newest kernel)
 Nothing is in this package: it depends on the newest kernel for emex64,
 so that an upgrade installs it.
EOF
"$PYTHON" "$HERE/host/mkdeb.py" "$KMETA" "$HERE/debs/linux-image-emex64_${LINUX_PACKAGE_VERSION}_emex64e.deb"
KDBG=$BUILD/linux-image-dbg
rm -rf "$KDBG"
mkdir -p "$KDBG/DEBIAN" "$KDBG/usr/lib/debug/boot"
cp "$BUILD/linux/vmlinux" "$KDBG/usr/lib/debug/boot/vmlinux-$KERNEL_RELEASE"
cat > "$KDBG/DEBIAN/control" <<EOF
Package: $KIMAGE-dbg
Version: $LINUX_PACKAGE_VERSION
Architecture: emex64e
Maintainer: emexLabs <apt@emexlabs.org>
Section: debug
Priority: optional
Description: Linux $KERNEL_RELEASE for emex64, with its symbols
 vmlinux, the kernel before its symbols were taken out
 (/usr/lib/debug/boot/vmlinux-$KERNEL_RELEASE): what a debugger wants,
 and what the addresses of an oops are looked up in.
EOF
"$PYTHON" "$HERE/host/mkdeb.py" "$KDBG" "$HERE/debs/${KIMAGE}-dbg_${LINUX_PACKAGE_VERSION}_emex64e.deb"

# rootfs
echo "== root file system"
ROOT=$BUILD/rootfs
rm -rf "$ROOT"
mkdir -p "$ROOT"
(cd "$SYSROOT" && tar cf - --exclude='*.la' \
    --exclude=./usr/share/info --exclude=./usr/share/doc \
    --exclude=./usr/share/gtk-doc --exclude=./usr/share/locale .) | (cd "$ROOT" && tar xf -)
find "$ROOT/usr/share/i18n/charmaps" -type f ! -name UTF-8.gz -exec rm -f {} +
mkdir -p "$ROOT/usr/lib/locale"
find "$ROOT/usr" -type f \( -perm -u+x -o -name '*.so*' \) | while read -r f; do
    if [ "$(head -c 4 "$f" | od -An -c | tr -d ' ')" = 177ELF ]; then
        "$EMEX64_LLVM/llvm-strip" --strip-unneeded "$f" 2>/dev/null || true
    fi
done
(cd "$HERE/rootfs-gnu" && tar cf - .) | (cd "$ROOT" && tar xf -)
(cd "$HERE/rootfs-gnu" && find . -mindepth 1) | while read -r p; do
    if [ -L "$ROOT/$p" ] || [ ! -e "$ROOT/$p" ]; then
        continue
    elif [ -d "$ROOT/$p" ]; then
        chmod 755 "$ROOT/$p"
    else
        case $p in
        ./usr/bin/*|./usr/sbin/*|./usr/libexec/*) chmod 755 "$ROOT/$p" ;;
        *) chmod 644 "$ROOT/$p" ;;
        esac
    fi
done
(cd "$KPKG" && tar cf - --exclude=./DEBIAN .) | (cd "$ROOT" && tar xf -)
mkdir -p "$ROOT/etc/systemd/system/sysinit.target.wants"
ln -sf /usr/lib/systemd/system/emex64-depmod.service \
    "$ROOT/etc/systemd/system/sysinit.target.wants/emex64-depmod.service"
ln -sf /usr/lib/systemd/system/sys-firmware-efi-efivars.mount \
    "$ROOT/etc/systemd/system/sysinit.target.wants/sys-firmware-efi-efivars.mount"
mkdir -p "$ROOT/boot/efi"
mkdir -p "$ROOT/proc" "$ROOT/sys" "$ROOT/dev" "$ROOT/run" "$ROOT/tmp" "$ROOT/root" \
    "$ROOT/mnt" "$ROOT/var" "$ROOT/home" "$ROOT/usr/local/bin"
chmod 1777 "$ROOT/tmp"
chmod 700 "$ROOT/root"
rm -rf "$ROOT/var/run" "$ROOT/var/lock"
ln -s ../run "$ROOT/var/run"
ln -s ../run/lock "$ROOT/var/lock"
if [ -d "$ROOT/usr/sbin" ] && [ ! -L "$ROOT/usr/sbin" ]; then
    for f in "$ROOT/usr/sbin"/* "$ROOT/usr/sbin"/.[!.]*; do
        [ -e "$f" ] || [ -L "$f" ] || continue
        b=$ROOT/usr/bin/$(basename "$f")
        [ -e "$b" ] || [ -L "$b" ] || mv "$f" "$b"
    done
    rm -rf "$ROOT/usr/sbin"
    ln -s bin "$ROOT/usr/sbin"
fi
chmod 600 "$ROOT/etc/shadow" "$ROOT/etc/gshadow"
: > "$ROOT/etc/machine-id"
generate_version_files "$ROOT"
ln -sf ../usr/lib/os-release "$ROOT/etc/os-release"
case $KEYMAP in
de) echo "KEYMAP=de-latin1-nodeadkeys" > "$ROOT/etc/vconsole.conf" ;;
*) echo "KEYMAP=$KEYMAP" > "$ROOT/etc/vconsole.conf" ;;
esac
mkdir -p "$ROOT/etc/systemd/system/getty.target.wants"
mkdir -p "$ROOT/etc/systemd/system/serial-getty@.service.d"
cat > "$ROOT/etc/systemd/system/serial-getty@.service.d/term.conf" <<'EOF'
[Service]
Environment=TERM=xterm-256color
EOF
ln -sf /usr/lib/systemd/system/getty@.service \
    "$ROOT/etc/systemd/system/getty.target.wants/getty@tty1.service"
ln -sf /usr/lib/systemd/system/multi-user.target "$ROOT/etc/systemd/system/default.target"
mkdir -p "$ROOT/etc/systemd/system/multi-user.target.wants" "$ROOT/etc/systemd/system/sockets.target.wants" \
    "$ROOT/etc/systemd/system/sysinit.target.wants" "$ROOT/etc/systemd/network" "$ROOT/var/empty"
rm -f "$ROOT/etc/systemd/system/sys-subsystem-net-devices-eth0.device.wants/emex64-network.service" \
    "$ROOT/etc/systemd/system/multi-user.target.wants/emex64-network.service"
rmdir "$ROOT/etc/systemd/system/sys-subsystem-net-devices-eth0.device.wants" 2>/dev/null || true
ln -sf /usr/lib/systemd/system/systemd-networkd.service \
    "$ROOT/etc/systemd/system/multi-user.target.wants/systemd-networkd.service"
ln -sf /usr/lib/systemd/system/systemd-networkd.service \
    "$ROOT/etc/systemd/system/dbus-org.freedesktop.network1.service"
ln -sf /usr/lib/systemd/system/systemd-networkd.socket \
    "$ROOT/etc/systemd/system/sockets.target.wants/systemd-networkd.socket"
ln -sf /usr/lib/systemd/system/systemd-networkd-varlink.socket \
    "$ROOT/etc/systemd/system/sockets.target.wants/systemd-networkd-varlink.socket"
ln -sf /usr/lib/systemd/system/systemd-network-generator.service \
    "$ROOT/etc/systemd/system/sysinit.target.wants/systemd-network-generator.service"
ln -sf /dev/null "$ROOT/etc/systemd/network/99-default.link"
ln -sf /usr/lib/systemd/system/systemd-timesyncd.service \
    "$ROOT/etc/systemd/system/sysinit.target.wants/systemd-timesyncd.service"
chmod 755 "$ROOT/var/empty"
mkdir -p "$ROOT/var/lib/dpkg/info" "$ROOT/var/lib/dpkg/updates" "$ROOT/var/lib/dpkg/triggers" \
    "$ROOT/var/lib/dpkg/alternatives" "$ROOT/etc/dpkg/dpkg.cfg.d"
: > "$ROOT/var/lib/dpkg/available"
: > "$ROOT/var/lib/dpkg/status"
mkdir -p "$ROOT/var/lib/apt/lists/partial" "$ROOT/var/lib/apt/mirrors/partial" \
    "$ROOT/var/lib/apt/periodic" "$ROOT/var/cache/apt/archives/partial" "$ROOT/var/log/apt" \
    "$ROOT/etc/apt/apt.conf.d" "$ROOT/etc/apt/preferences.d" "$ROOT/etc/apt/sources.list.d" \
    "$ROOT/etc/apt/trusted.gpg.d" "$ROOT/etc/apt/auth.conf.d" "$ROOT/etc/apt/keyrings"
if [ -s "$ROOT/etc/apt/keyrings/emexlabs.gpg" ]; then
    APT_TRUST="Signed-By: /etc/apt/keyrings/emexlabs.gpg"
else
    APT_TRUST="Trusted: yes"
    echo "no rootfs-gnu/etc/apt/keyrings/emexlabs.gpg: emexlabs.org/apt is used without checking its signature"
fi
cat > "$ROOT/etc/apt/sources.list.d/emexlabs.sources" <<EOF
# emexLabs: packages for emex64e (apt takes the ones for this
# architecture out of the repository's Packages)
Types: deb
URIs: https://emexlabs.org/apt/
Suites: ./
$APT_TRUST
EOF
rm -rf "$ROOT/usr/lib/udev/hwdb.d" "$ROOT/usr/lib/udev/hwdb.bin" "$ROOT/etc/udev/hwdb.bin"
ln -sf /dev/null "$ROOT/etc/systemd/system/systemd-hwdb-update.service"
rm -f "$ROOT/etc/sudoers.dist"
mkdir -p "$ROOT/etc/sudoers.d"
chmod 440 "$ROOT/etc/sudoers" "$ROOT/etc/sudoers.d"/* 2>/dev/null || true
chmod 750 "$ROOT/etc/sudoers.d"
for p in usr/bin/passwd usr/bin/su usr/bin/chsh usr/bin/chfn usr/bin/newgrp \
         usr/bin/gpasswd usr/bin/sudo usr/bin/mount usr/bin/umount usr/bin/ping usr/bin/ping6 \
         usr/bin/traceroute; do
    [ -f "$ROOT/$p" ] && chmod 4755 "$ROOT/$p"
done

# Create boot payloads
build_system
build_ramdisk
package_epsw
build_update
package_ota
