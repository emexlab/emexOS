#!/bin/sh
set -e

HERE=$(cd "$(dirname "$0")" && pwd)

ECID_FILE="$HERE/eBoot/Build/ecid"

if [ ! -s "$ECID_FILE" ]; then
    mkdir -p "$HERE/eBoot/Build"
    ECID="0x$(openssl rand -hex 8)"
    printf '%s\n' "$ECID" > "$ECID_FILE"
    printf '\033[1;94m=> Generated ECID: %s\033[0m\n' "$ECID"
else
    ECID=$(cat "$ECID_FILE")
fi

VM_PID=
TSS_PID=
TSS_DB=

VM="$HERE/EmexToolchain/build/bin/emex64vm"
EPSW="$HERE/Build/Shira_1.0.0_1A1_Restore.epsw"

export PATH="$HERE/Build/irecovery/bin:$PATH"

cleanup()
{
    if [ -n "$VM_PID" ]; then
        kill "$VM_PID" 2>/dev/null || true
        wait "$VM_PID" 2>/dev/null || true
    fi

    if [ -n "$TSS_PID" ]; then
        kill "$TSS_PID" 2>/dev/null || true
        wait "$TSS_PID" 2>/dev/null || true
    fi

    if [ -n "$TSS_DB" ]; then
        rm -rf "$TSS_DB"
    fi
}

trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

log()
{
    printf '\033[1;94m=> %s\033[0m\n' "$*"
}

# TSS
if nc -z 127.0.0.1 8080 2>/dev/null; then
    log "Port 8080 is already in use"
    exit 1
fi

# NAND
rm -rf "$HERE/Build/public.img"
mkdir -p "$HERE/Build"

if [ ! -f "$HERE/Build/public.img" ]; then
    dd if=/dev/zero \
        of="$HERE/Build/public.img" \
        bs=1048576 count=4086
fi

# VM
log "Starting an emex64vm in DFU mode"

"$VM" \
    --ecid "$ECID" \
    --display on \
    --display:resolution 1280 720 \
    --nvme "$HERE/Build/public.img" \
    -m:gb 8 \
    --net user \
    >/dev/null 2>&1 &

VM_PID=$!

# Restore
if [ "$(uname -s)" = "Linux" ]; then
    LD_PRELOAD="$HERE/Build/irecovery/lib/libusb_udc.so" "$HERE/Build/edevicerestore" --latest
else
    "$HERE/Build/edevicerestore" --latest
fi

wait "$VM_PID"
VM_PID=
