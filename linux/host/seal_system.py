#!/usr/bin/env python3

import hashlib
import pathlib
import secrets
import sys

BLOCK_SIZE = 4096
HASH_SIZE = 32
HASHES_PER_BLOCK = BLOCK_SIZE // HASH_SIZE
SYSTEM_LIMIT = 2 * 1024**3

image = pathlib.Path(sys.argv[1])
size = image.stat().st_size

if not size or size % BLOCK_SIZE:
    raise SystemExit("SSV: invalid filesystem size")

data_blocks = size // BLOCK_SIZE
salt = secrets.token_bytes(32)


def digest(block):
    return hashlib.sha256(salt + block).digest()


def pack_level(hashes):
    blocks = []

    for i in range(0, len(hashes), HASHES_PER_BLOCK):
        block = b"".join(hashes[i:i + HASHES_PER_BLOCK])
        blocks.append(block.ljust(BLOCK_SIZE, b"\0"))

    return blocks


with image.open("rb") as f:
    hashes = [
        digest(f.read(BLOCK_SIZE))
        for _ in range(data_blocks)
    ]

levels = []

while len(hashes) > 1:
    blocks = pack_level(hashes)
    levels.append(blocks)
    hashes = [digest(block) for block in blocks]

root_hash = hashes[0]

tree_size = sum(len(level) * BLOCK_SIZE for level in levels)

if size + tree_size > SYSTEM_LIMIT:
    raise SystemExit("SSV: sealed image exceeds System partition")

with image.open("ab") as f:
    for level in reversed(levels):
        for block in level:
            f.write(block)

print(
    f'SSV_DATA_BLOCKS={data_blocks}\n'
    f'SSV_HASH_START={data_blocks}\n'
    f'SSV_SECTORS={size // 512}\n'
    f'SSV_ROOT_HASH={root_hash.hex()}\n'
    f'SSV_SALT={salt.hex()}'
)
