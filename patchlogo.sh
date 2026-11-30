#!/usr/bin/env bash
set -euo pipefail

usage="Usage: $0 <png_file> <size>"

png_file="${1:?$usage}"
size="${2:?$usage}"

eBoot/Build/tools/logo $png_file eBoot/Build/bin/emexlogo.bin $size
eBoot/Build/tools/img4 --ecid $(cat eBoot/Build/ecid) --kbag prod:00112233445566778899aabbccddeeff:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef sign "$HOME/.emexlabs/img4" logo "logo" eBoot/Build/bin/emexlogo.bin eBoot/Build/bin/emexlogo.img4

rm -rf eBoot/Build/disk.img
make -C eBoot Build/disk.img
