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

rm -rf $HERE/linux/Build/user.img
if [ ! -f $HERE/linux/Build/user.img ]; then
    dd if=/dev/zero of=$HERE/linux/Build/user.img bs=1048576 count=4086
fi

log "starting a emex64vm in DFU mode"
"$VM" \
    -f "$FIRMWARE" \
    --ecid "$ECID" \
    --display on \
    --display:resolution 1280 720 \
    --nvme $HERE/linux/Build/user.img \
    -m:gb 8 \
    --net user \
    >/dev/null 2>&1 &
VM_PID=$!

# booting into recovery environment
$HERE/Build/irecovery/bin/irecovery -f eBoot/Build/img4/ebss.img4
$HERE/Build/irecovery/bin/irecovery -f eBoot/Build/img4/ebec.img4

wait "$VM_PID"
VM_PID=
