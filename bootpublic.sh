#!/bin/sh
set -e

HERE=$(cd "$(dirname "$0")" && pwd)
ECID=$(cat "$HERE/eBoot/Build/ecid")

VM_PID=
TSS_PID=
TSS_DB=

VM="$HERE/EmexToolchain/build/bin/emex64vm"
FIRMWARE="$HERE/eBoot/Build/img4/securerom.img"

IMG4="$HERE/eBoot/Build/tools/img4"
KEYS="$HOME/.emexlabs/img4"
EPSW="$HERE/Build/Shira_1.0.0_1A1_Restore.epsw"

export PATH="$HERE/Build/irecovery/bin:$PATH"
export EDR_TSS_URL="http://127.0.0.1:8080/tss/controller?action=2"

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

TSS_DB=$(mktemp -d)

log "Registering firmware with TSS"

"$IMG4" register "$TSS_DB" 1A1 "$EPSW"

log "Starting local TSS server"

"$IMG4" serve "$KEYS" "$TSS_DB" 8080 &
TSS_PID=$!

attempt=0

until curl -fsS --max-time 1 \
    http://127.0.0.1:8080/health >/dev/null 2>&1
do
    if ! kill -0 "$TSS_PID" 2>/dev/null; then
        log "TSS server failed to start"
        exit 1
    fi

    attempt=$((attempt + 1))

    if [ "$attempt" -ge 50 ]; then
        log "TSS server startup timed out"
        exit 1
    fi

    sleep 0.1
done

log "TSS server is ready"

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
    -f "$FIRMWARE" \
    --ecid "$ECID" \
    --display on \
    --display:resolution 1280 720 \
    --nvme "$HERE/Build/public.img" \
    -m:gb 8 \
    --net user \
    >/dev/null 2>&1 &

VM_PID=$!

# Restore
"$HERE/Build/edevicerestore" --latest

wait "$VM_PID"
VM_PID=
