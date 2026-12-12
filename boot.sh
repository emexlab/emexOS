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
KEYS="${IMG4_KEYS:-$HOME/.emexlabs/img4}"

ECID_FILE="$HERE/eBoot/Build/ecid"
LOCAL_NAND="$HERE/linux/Build/user.img"
PUBLIC_NAND="$HERE/Build/public.img"

EPSW=""
BUILD_ID="$SHIRA_BUILD"
OTA=""
ROM_BUILD=""
STORE="$HERE/Build/ReleaseStore"
CATALOGS="$HERE/Build/Catalogs"

TSS_PORT="8080"
MEM_GB="8"
ECID=""
KEEP_NAND=0
NO_BOOT=0
NO_RESTORE=0
HEADLESS=0

VM_PID=""
TSS_PID=""
CATALOG_TMP=""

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

  catalogs              Import and export local release catalogs; no VM
  clean [public|local]  Removes NAND image(s) (default: both)

Options:
  -k, --keep-nand       Reuse existing NAND image instead of recreating it
      --no-boot         Do not start emex64vm (restore an already-running target)
      --no-restore      Start VM (and local TSS) without running edevicerestore
  -e, --epsw <path>     Restore bundle for 'local' (default: Build/Shira_<version>_<build>_Restore.epsw)
      --ota <path>      OTA archive (default: Build/Shira_<version>_<build>_OTA.zip)
      --rom-build <id>  ROM release ID (default: selected build)
      --store <path>    Local development store (default: $STORE)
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
    if [[ -n "$CATALOG_TMP" ]]; then
        rm -rf -- "$CATALOG_TMP"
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

# All local artifacts are measured by IMG4. Reusing an existing build is
# permitted only when the complete archive has exactly the registered bytes.
ensure_release() {
    local kind="$1" build="$2" file="$3" rows rc
    rows=$("$IMG4" release-list "$STORE")
    if python3 - "$kind" "$build" "$file" 3<<<"$rows" <<'PYCODE'
import hashlib, json, os, sys
kind, build, path = sys.argv[1:]
with os.fdopen(3) as f:
    rows = json.load(f)["releases"]
row = next((r for r in rows if r["kind"] == kind and r["build"] == build), None)
if row is None:
    sys.exit(10)
h = hashlib.sha256()
with open(path, "rb") as f:
    size = os.fstat(f.fileno()).st_size
    for chunk in iter(lambda: f.read(1024 * 1024), b""):
        h.update(chunk)
if size != row["size"] or h.hexdigest() != row["sha256"]:
    print(f"{kind} {build}: bytes differ from registered artifact; choose a new build ID", file=sys.stderr)
    sys.exit(11)
PYCODE
    then
        log "Reusing registered $kind ($build)"
    else
        rc=$?
        [[ "$rc" -eq 10 ]] || die "Cannot reuse $kind $build in $STORE"
        log "Importing $kind ($build)"
        "$IMG4" release-import "$STORE" "$kind" "$build" "$file"
    fi
}

prepare_catalogs() {
    local rom_file="$HERE/Build/SecureROM_${ROM_BUILD}.bin"
    [[ "$BUILD_ID" =~ ^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$ ]] || die "Invalid build ID"
    [[ "$ROM_BUILD" =~ ^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$ ]] || die "Invalid ROM build ID"
    [[ -x "$IMG4" ]] || die "IMG4 tool not found at $IMG4"
    [[ -f "$EPSW" && -s "$EPSW" ]] || die "Restore bundle not found at $EPSW"
    [[ -f "$OTA" && -s "$OTA" ]] || die "OTA bundle not found at $OTA (run linux/build.sh --update-only and --ota-only)"
    [[ -f "$BOOTROM" && -s "$BOOTROM" ]] || die "Local SecureROM not found at $BOOTROM"
    command -v python3 >/dev/null || die "python3 is required for catalog checks"
    mkdir -p "$HERE/Build"
    python3 - "$BOOTROM" "$rom_file" <<'PYCODE'
import os, shutil, sys, tempfile
src, dst = sys.argv[1:]
def equal(a, b):
    with open(a, "rb") as x, open(b, "rb") as y:
        while True:
            p, q = x.read(1024*1024), y.read(1024*1024)
            if p != q: return False
            if not p: return True
if not os.path.exists(dst):
    fd, tmp = tempfile.mkstemp(prefix=".rom-", dir=os.path.dirname(dst))
    try:
        with os.fdopen(fd, "wb") as out, open(src, "rb") as inp:
            shutil.copyfileobj(inp, out)
            out.flush(); os.fsync(out.fileno())
        try: os.link(tmp, dst)
        except FileExistsError: pass
    finally: os.unlink(tmp)
if not equal(src, dst):
    sys.exit("ROM release already exists with different bytes; use --rom-build NEW_ID")
PYCODE
    "$IMG4" release-init "$STORE"
    ensure_release firmware "$BUILD_ID" "$EPSW"
    ensure_release ota "$BUILD_ID" "$OTA"
    ensure_release rom "$ROM_BUILD" "$rom_file"
    "$IMG4" release-publish "$STORE" firmware "$BUILD_ID"
    "$IMG4" release-publish "$STORE" ota "$BUILD_ID"
    "$IMG4" release-publish "$STORE" rom "$ROM_BUILD"
    # Development store only; never modifies remote signing policy.
    "$IMG4" release-enable "$STORE" "$BUILD_ID"
}

start_local_tss() {
    if nc -z 127.0.0.1 "$TSS_PORT" 2>/dev/null; then
        die "Port $TSS_PORT is already in use"
    fi
    prepare_catalogs
    log "Starting unified IMG4 server on port $TSS_PORT"
    "$IMG4" serve-store "$KEYS" "$STORE" "$TSS_PORT" &
    TSS_PID=$!
    local attempt=0
    until curl -fsS --noproxy '*' --max-time 1 "http://127.0.0.1:${TSS_PORT}/health" >/dev/null 2>&1; do
        kill -0 "$TSS_PID" 2>/dev/null || die "IMG4 server failed to start"
        attempt=$((attempt + 1))
        [[ "$attempt" -lt 50 ]] || die "IMG4 server startup timed out"
        sleep 0.1
    done
    log "IMG4 server is ready"
}

export_catalogs() {
    local origin="http://127.0.0.1:${TSS_PORT}" name
    CATALOG_TMP=$(mktemp -d "$HERE/Build/.catalogs.XXXXXX")
    for name in firmware ota roms releases; do
        curl -fsS --noproxy '*' --max-time 60 "$origin/api/v1/$name" -o "$CATALOG_TMP/$name.json"
    done
    curl -fsS --noproxy '*' --max-time 60 "$origin/api/v1/ota/catalog.plist" -o "$CATALOG_TMP/ota.plist"
    # Validate that the selected releases are actually visible before publishing snapshots.
    python3 - "$CATALOG_TMP" "$BUILD_ID" "$ROM_BUILD" <<'PYCODE'
import json, pathlib, plistlib, sys
root = pathlib.Path(sys.argv[1]); build, rom = sys.argv[2:]
for name, ident in (("firmware", build), ("ota", build), ("roms", rom)):
    rows = json.loads((root / (name+".json")).read_text())["builds"]
    if not any(r["build"] == ident and (name == "roms" or r["signed"]) for r in rows):
        sys.exit(f"Missing published release: {name}/{ident}")
json.loads((root / "releases.json").read_text())["releases"]
with (root / "ota.plist").open("rb") as f:
    if not any(r["build"] == build and r["signed"] for r in plistlib.load(f)["builds"]):
        sys.exit("Missing signed OTA in plist catalog")
PYCODE
    mkdir -p "$CATALOGS"
    for name in firmware.json ota.json roms.json releases.json ota.plist; do
        mv -f "$CATALOG_TMP/$name" "$CATALOGS/$name"
    done
    rmdir "$CATALOG_TMP"
    CATALOG_TMP=""
    log "Catalog snapshots saved to $CATALOGS"
}

cmd_catalogs() {
    start_local_tss
    export_catalogs
    log "Release store: $STORE"
    log "EPSW: $EPSW"
    log "OTA: $OTA"
    log "ROM: $HERE/Build/SecureROM_${ROM_BUILD}.bin"
    log "Ready for explicit remote uploads (nothing uploaded automatically)"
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
    if [[ "$NO_BOOT" -eq 0 ]]; then
        prepare_nand "$PUBLIC_NAND"
        start_vm "$PUBLIC_NAND"
    fi
    if [[ "$NO_RESTORE" -eq 0 ]]; then
        run_edevicerestore --latest
    fi
    if [[ -n "$VM_PID" ]]; then
        wait "$VM_PID"
        VM_PID=""
    fi
}

cmd_local() {
    [[ -f "$BOOTROM" ]] || die "Local SecureROM not found at $BOOTROM"
    [[ -f "$EPSW" ]] || die "Restore bundle not found at $EPSW"
    export EDR_TSS_URL="http://127.0.0.1:${TSS_PORT}/tss/controller?action=2"
    ensure_ecid
    start_local_tss
    export_catalogs
    if [[ "$NO_BOOT" -eq 0 ]]; then
        prepare_nand "$LOCAL_NAND"
        start_vm "$LOCAL_NAND" "$HERE/Build/SecureROM_${ROM_BUILD}.bin"
    fi
    if [[ "$NO_RESTORE" -eq 0 ]]; then
        run_edevicerestore "$EPSW"
    fi
    if [[ -n "$VM_PID" ]]; then
        wait "$VM_PID"
        VM_PID=""
    elif [[ "$NO_RESTORE" -eq 1 && -n "$TSS_PID" ]]; then
        wait "$TSS_PID"
        TSS_PID=""
    fi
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

        --no-boot)
            NO_BOOT=1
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

        --ota|--rom-build|--store)
            require_value "$@"
            case "$1" in
                --ota) OTA="$2" ;;
                --rom-build) ROM_BUILD="$2" ;;
                --store) STORE="$2" ;;
            esac
            shift 2
            ;;
        --ota=*) OTA="${1#*=}"; shift ;;
        --rom-build=*) ROM_BUILD="${1#*=}"; shift ;;
        --store=*) STORE="${1#*=}"; shift ;;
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

EPSW="${EPSW:-$HERE/Build/Shira_${SHIRA_VERSION}_${BUILD_ID}_Restore.epsw}"
OTA="${OTA:-$HERE/Build/Shira_${SHIRA_VERSION}_${BUILD_ID}_OTA.zip}"
ROM_BUILD="${ROM_BUILD:-$(shasum -a 256 "$BOOTROM" | cut -c1-16)}"

COMMAND="${POSITIONAL[0]}"
SUBARG="${POSITIONAL[1]:-}"

case "$COMMAND" in
    public)
        cmd_public
        ;;
    local)
        cmd_local
        ;;
    catalogs)
        cmd_catalogs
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
