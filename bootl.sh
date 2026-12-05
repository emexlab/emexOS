#!/bin/sh
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ECID=$(cat "$HERE/eBoot/Build/ecid")
VM_PID=

VM="$HERE/EmexToolchain/build/bin/emex64vm"
FIRMWARE="$HERE/eBoot/Build/img4/securerom.img"

# fixing up path env
export PATH=$HERE/Build/irecovery/bin:$PATH

cleanup()
{
    if [ -n "$VM_PID" ]; then
        kill "$VM_PID" 2>/dev/null || true
        wait "$VM_PID" 2>/dev/null || true
    fi
}

trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

retry()
{
    attempts=0

    until irecovery "$@"; do
        if ! kill -0 "$VM_PID" 2>/dev/null; then
            echo "restore: VM terminated unexpectedly" >&2
            exit 1
        fi

        attempts=$((attempts + 1))

        if [ "$attempts" -ge 120 ]; then
            echo "restore: device timeout" >&2
            exit 1
        fi

        sleep 1
    done
}

log()
{
    printf '\033[1;94m=> %s\033[0m\n' "$*"
}

if [ ! -f $HERE/linux/Build/user.img ]; then
    dd if=/dev/zero of=$HERE/linux/Build/user.img bs=1048576 count=4086
fi

log "starting a emex64vm in DFU mode"
"$VM" \
    -f "$FIRMWARE" \
    --ecid "$ECID" \
    --display on \
    --display:resolution 800 600 \
    --nvme $HERE/linux/Build/user.img \
    -m:gb 2 \
    >/dev/null 2>&1 &
VM_PID=$!

log "waiting for DFU device"
retry -q

# booting into recovery environment
log "booting into recovery environment"
retry -f $HERE/linux/Build/img4/eBSS.img4
retry -f $HERE/linux/Build/img4/eBEC.img4

# preparing for boot
log "preparing for booting linux"
retry -f $HERE/linux/Build/img4/emexlogo.img4
retry -c "setpicture 0"
retry -f $HERE/linux/Build/img4/ramdisk.img4
retry -c "ramdisk"

# booting into linux
log "booting into linux ramdisk"
retry -f $HERE/linux/Build/img4/linux.img4
retry -c "boot-args -v quiet loglevel=0"
retry -c "bootx"

log "ramdisk shall boot, have fun"

wait "$VM_PID"
VM_PID=
