#!/usr/bin/env bash
#
# SPDX-License-Identifier: LicenseRef-EPSL-1.2
#
# Copyright (C) 2026 emexlab
#
# This file is part of emexOS.
#
# Licensed under the emexLabs Public Source License, version 1.2
# (EPSL 1.2).
#
# Private use and modification are permitted under the license.
# Redistribution of source or binaries, modified or unmodified,
# requires prior written permission from emexLabs.
#
# External deployment is subject to the source-availability
# requirements and other conditions of the license.
#
# Provided "AS IS", without warranty, to the extent permitted by law.
#
# See LICENSE for the full license terms.
#

set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)

source "$HERE/linux/VERSIONS"

VM="$HERE/EmexToolchain/build/bin/emex64vm"
BOOTROM="$HERE/eBoot/Build/img4/securerom.img"
IMG4="$HERE/eBoot/Build/tools/img4"
KEYS="$HOME/.emexlabs/img4"

ECID_FILE="$HERE/eBoot/Build/ecid"
LOCAL_NAND="$HERE/linux/Build/user.img"
PUBLIC_NAND="$HERE/Build/public.img"

EPSW="$HERE/Build/Shira_${SHIRA_VERSION}_${SHIRA_BUILD}_Restore.epsw"
BUILD_ID="$SHIRA_BUILD"
TSS_PORT="8080"
MEM_GB="8"
ECID=""
KEEP_NAND=0
NO_RESTORE=0
HEADLESS=0

VM_PID=""
TSS_PID=""
TSS_DB=""

export PATH="$HERE/Build/irecovery/bin:$PATH"

usage() {
    cat <<EOF
Usage: $(basename "$0") [options] <command> [args...]

Commands:
  public                Boots with our public SecureROM build and
                        restores with our public firmware both stored
                        on gs.emexlabs.org which is also the public
                        TSS server from us.
  local                 Boots with your local SecureROM build and
                        restores with your local firmware both stored
                        locally on your device and also hosts the TSS
                        server locally on your device.
  clean [public|local]  Removes NAND image(s) (default: both)

Options:
  -k, --keep-nand       Reuse existing NAND image instead of recreating it
      --no-restore      Start VM (and local TSS) without running edevicerestore
  -e, --epsw <path>     Restore bundle for 'local' (default: $EPSW)
  -b, --build <id>      Build ID for local TSS (default: $BUILD_ID)
  -p, --port <port>     Port for local TSS server (default: $TSS_PORT)
      --ecid <hex>      Override device ECID
  -m, --memory <gb>     VM memory in GB (default: $MEM_GB)
      --headless        Run emex64vm without display output
  -h, --help            Show this help message
EOF
}

log() {
    printf '\033[1;94m=> %s\033[0m\n' "$*"
}

die() {
    printf '\033[1;91merror: %s\033[0m\n' "$*" >&2
    exit 1
}

require_value() {
    if [[ $# -lt 2 || -z "$2" ]]; then
        die "$1 requires a value"
    fi
}

cleanup() {
    if [[ -n "$VM_PID" ]]; then
        kill "$VM_PID" 2>/dev/null || true
        wait "$VM_PID" 2>/dev/null || true
    fi

    if [[ -n "$TSS_PID" ]]; then
        kill "$TSS_PID" 2>/dev/null || true
        wait "$TSS_PID" 2>/dev/null || true
    fi

    if [[ -n "$TSS_DB" ]]; then
        rm -rf "$TSS_DB"
    fi
}

trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

ensure_ecid() {
    if [[ -n "$ECID" ]]; then
        return
    fi

    if [[ ! -s "$ECID_FILE" ]]; then
        mkdir -p "$(dirname "$ECID_FILE")"
        ECID="0x$(openssl rand -hex 8)"
        printf '%s\n' "$ECID" > "$ECID_FILE"
        log "Generated ECID: $ECID"
    else
        ECID=$(cat "$ECID_FILE")
    fi
}

prepare_nand() {
    local nand_path="$1"

    mkdir -p "$(dirname "$nand_path")"

    if [[ "$KEEP_NAND" -eq 0 ]]; then
        rm -f "$nand_path"
    fi

    if [[ ! -f "$nand_path" ]]; then
        log "Creating NAND image ($nand_path)"
        dd if=/dev/zero of="$nand_path" bs=1048576 count=4086 status=none
    fi
}

start_local_tss() {
    if nc -z 127.0.0.1 "$TSS_PORT" 2>/dev/null; then
        die "Port $TSS_PORT is already in use"
    fi

    TSS_DB=$(mktemp -d)

    log "Registering firmware ($BUILD_ID) with TSS"
    "$IMG4" register "$TSS_DB" "$BUILD_ID" "$EPSW"

    log "Starting local TSS server on port $TSS_PORT"
    "$IMG4" serve "$KEYS" "$TSS_DB" "$TSS_PORT" &
    TSS_PID=$!

    local attempt=0
    until curl -fsS --max-time 1 "http://127.0.0.1:${TSS_PORT}/health" >/dev/null 2>&1; do
        if ! kill -0 "$TSS_PID" 2>/dev/null; then
            die "TSS server failed to start"
        fi

        attempt=$((attempt + 1))
        if [[ "$attempt" -ge 50 ]]; then
            die "TSS server startup timed out"
        fi

        sleep 0.1
    done

    log "TSS server is ready"
}

start_vm() {
    local nand_path="$1"
    local rom_path="${2:-}"
    local vm_args=(
        --ecid "$ECID"
        --nvme "$nand_path"
        -m:gb "$MEM_GB"
        --net user
    )

    if [[ -n "$rom_path" ]]; then
        vm_args=(--bootrom "$rom_path" "${vm_args[@]}")
    fi

    if [[ "$HEADLESS" -eq 1 ]]; then
        vm_args+=(--display off)
    else
        vm_args+=(--display on --display:resolution 1280 720)
    fi

    log "Starting emex64vm"
    "$VM" "${vm_args[@]}" >/dev/null 2>&1 &
    VM_PID=$!
}

run_edevicerestore() {
    if [[ "$(uname -s)" == "Linux" ]]; then
        LD_PRELOAD="$HERE/Build/irecovery/lib/libusb_udc.so" \
            "$HERE/Build/edevicerestore" "$@"
    else
        "$HERE/Build/edevicerestore" "$@"
    fi
}

cmd_public() {
    unset EDR_TSS_URL
    ensure_ecid
    prepare_nand "$PUBLIC_NAND"
    start_vm "$PUBLIC_NAND"

    if [[ "$NO_RESTORE" -eq 0 ]]; then
        run_edevicerestore --latest
    fi

    wait "$VM_PID"
    VM_PID=""
}

cmd_local() {
    [[ -f "$BOOTROM" ]] || die "Local SecureROM not found at $BOOTROM"
    [[ -f "$EPSW" ]] || die "Restore bundle not found at $EPSW"

    export EDR_TSS_URL="http://127.0.0.1:${TSS_PORT}/tss/controller?action=2"

    ensure_ecid
    start_local_tss
    prepare_nand "$LOCAL_NAND"
    start_vm "$LOCAL_NAND" "$BOOTROM"

    if [[ "$NO_RESTORE" -eq 0 ]]; then
        run_edevicerestore "$EPSW"
    fi

    wait "$VM_PID"
    VM_PID=""
}

cmd_clean() {
    local target="${1:-all}"

    case "$target" in
        all)
            log "Removing public and local NAND images"
            rm -f "$PUBLIC_NAND" "$LOCAL_NAND"
            ;;
        public)
            log "Removing public NAND image"
            rm -f "$PUBLIC_NAND"
            ;;
        local)
            log "Removing local NAND image"
            rm -f "$LOCAL_NAND"
            ;;
        *)
            die "unknown clean target '$target' (expected: public, local)"
            ;;
    esac
}

POSITIONAL=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        -k|--keep-nand)
            KEEP_NAND=1
            shift
            ;;
        --no-restore)
            NO_RESTORE=1
            shift
            ;;
        --headless)
            HEADLESS=1
            shift
            ;;
        -e|--epsw)
            require_value "$@"
            EPSW="$2"
            shift 2
            ;;
        --epsw=*)
            EPSW="${1#*=}"
            shift
            ;;
        -b|--build)
            require_value "$@"
            BUILD_ID="$2"
            shift 2
            ;;
        --build=*)
            BUILD_ID="${1#*=}"
            shift
            ;;
        -p|--port)
            require_value "$@"
            TSS_PORT="$2"
            shift 2
            ;;
        --port=*)
            TSS_PORT="${1#*=}"
            shift
            ;;
        --ecid)
            require_value "$@"
            ECID="$2"
            shift 2
            ;;
        --ecid=*)
            ECID="${1#*=}"
            shift
            ;;
        -m|--memory)
            require_value "$@"
            MEM_GB="$2"
            shift 2
            ;;
        --memory=*)
            MEM_GB="${1#*=}"
            shift
            ;;
        --)
            shift
            while [[ $# -gt 0 ]]; do
                POSITIONAL+=("$1")
                shift
            done
            break
            ;;
        -*)
            echo "error: unknown flag '$1'" >&2
            usage >&2
            exit 1
            ;;
        *)
            POSITIONAL+=("$1")
            shift
            ;;
    esac
done

if [[ ${#POSITIONAL[@]} -eq 0 ]]; then
    echo "error: missing command" >&2
    usage >&2
    exit 1
fi

COMMAND="${POSITIONAL[0]}"
SUBARG="${POSITIONAL[1]:-}"

case "$COMMAND" in
    public)
        cmd_public
        ;;
    local)
        cmd_local
        ;;
    clean)
        cmd_clean "$SUBARG"
        ;;
    *)
        echo "error: unknown command '$COMMAND'" >&2
        usage >&2
        exit 1
        ;;
esac
