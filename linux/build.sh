#!/bin/sh

set -eu

# raise file descriptor limit just in case
for n in 65536 10240 4096; do
    if ulimit -n "$n" 2>/dev/null; then
        break
    fi
done

# getting versions
HERE=$(cd "$(dirname "$0")" && pwd)
HOST_DIR=$HERE/host
. "$HERE/VERSIONS"

EMEX64_ISA_LEVEL=${EMEX64_ISA_LEVEL:-22}
