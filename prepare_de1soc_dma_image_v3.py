#!/usr/bin/env python3
"""Safely convert a PassMark imageUSB backup to a patched RAW DE1-SoC disk image.

Read-only source. The result is a raw .img suitable for imageUSB's write operation.
Never writes to a physical disk or to the input backup.
"""
import argparse
import hashlib
import os
import struct
import sys

HEADER_SIZE = 512
SECTOR = 512
EXPECTED_RAW_SIZE = 15931539456
EXPECTED_ORIGINAL_A2_SHA = '1c4265adb9d09a9e626681ca518c15b5868d406fa3f1924883e39d891a95a413'
EXPECTED_CANDIDATE_SHA = '03fb6d586ec7aceba7f5d7509f39a31a9c5e2602d8e9913a3af082a7f3a9b965'
BLOCK = 8 * 1024 * 1024


def digest(data):
    return hashlib.sha256(data).hexdigest()


def copy_n(source, dest, count, hasher=None):
    remaining = count
    while remaining:
        chunk = source.read(min(BLOCK, remaining))
        if not chunk:
            raise ValueError('Unexpected end of source image')
        dest.write(chunk)
        if hasher:
            hasher.update(chunk)
        remaining -= len(chunk)


def sha256_range(path, offset, length):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        f.seek(offset)
        remaining = length
        while remaining:
            chunk = f.read(min(BLOCK, remaining))
            if not chunk:
                raise ValueError('Unexpected end of output image')
            h.update(chunk)
            remaining -= len(chunk)
    return h.digest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--backup', required=True)
    p.add_argument('--candidate', required=True)
    p.add_argument('--output', required=True)
    a = p.parse_args()

    source = os.path.abspath(a.backup)
    candidate_path = os.path.abspath(a.candidate)
    target = os.path.abspath(a.output)
    if len({os.path.normcase(x) for x in (source, candidate_path, target)}) != 3:
        raise ValueError('Backup, candidate, and output must be distinct paths')
    if os.path.exists(target):
        raise ValueError('Output already exists; refusing to overwrite: ' + target)

    size = os.path.getsize(source)
    if size != EXPECTED_RAW_SIZE + HEADER_SIZE:
        raise ValueError('Unexpected imageUSB image size: {} (expected {})'.format(size, EXPECTED_RAW_SIZE + HEADER_SIZE))
    with open(source, 'rb') as f:
        header = f.read(HEADER_SIZE)
        mbr = f.read(SECTOR)

    if not header.startswith('imageUSB'.encode('utf-16le')):
        raise ValueError('Missing PassMark imageUSB metadata header at file offset zero')
    recorded_size = struct.unpack_from('<Q', header, 48)[0]
    if recorded_size != EXPECTED_RAW_SIZE:
        raise ValueError('PassMark header records unexpected raw image length: {}'.format(recorded_size))
    if mbr[510:512] != b'\x55\xaa':
        raise ValueError('No MBR signature at offset 512 (after imageUSB header)')

    entries = []
    for i in range(4):
        at = 446 + 16*i
        part_type = mbr[at + 4]
        lba, sectors = struct.unpack_from('<II', mbr, at + 8)
        if part_type and sectors:
            entries.append((i + 1, part_type, lba, sectors))
        if sectors and (lba + sectors) * SECTOR > EXPECTED_RAW_SIZE:
            raise ValueError('Partition {} exceeds physical image'.format(i+1))
    print('MBR partitions:')
    for idx, t, lba, sectors in entries:
        print('  {}: type=0x{:02X}, start LBA={}, sectors={}, bytes={}'.format(idx, t, lba, sectors, sectors*SECTOR))

    a2 = [(idx, lba, sectors) for idx, t, lba, sectors in entries if t == 0xA2]
    if len(a2) != 1 or a2[0][2] != 2048:
        raise ValueError('Expected exactly one 1MiB Cyclone V A2 boot partition')
    idx, lba, sectors = a2[0]
    off = lba * SECTOR  # This is the RAW-disk offset; imageUSB source adds 512.
    count = sectors * SECTOR
    if off < SECTOR:
        raise ValueError('Invalid A2 offset')
    if os.path.getsize(candidate_path) != count:
        raise ValueError('Candidate must be exactly 1MiB')
    with open(candidate_path, 'rb') as f:
        candidate = f.read()
    if digest(candidate) != EXPECTED_CANDIDATE_SHA:
        raise ValueError('Candidate checksum mismatch')

    with open(source, 'rb') as f:
        f.seek(HEADER_SIZE + off)
        old = f.read(count)
    if digest(old) != EXPECTED_ORIGINAL_A2_SHA:
        raise ValueError('Original boot partition SHA256 differs from verified board backup')
    if candidate[0x40000:] != old[0x40000:]:
        raise ValueError('Candidate changes existing U-Boot or the rest of the A2 partition')
    for i in range(4):
        magic = struct.unpack_from('<I', candidate, i*0x10000 + 0x40)[0]
        if magic != 0x31305341:
            raise ValueError('Invalid Cyclone V preloader magic in slot {}'.format(i))

    print('Source: PassMark imageUSB backup, 512-byte metadata header detected')
    print('RAW image size:', EXPECTED_RAW_SIZE)
    print('Original A2 checksum: PASS')
    print('Candidate checksum: PASS')
    print('Existing U-Boot preservation: PASS')
    print('A2 RAW offset: 0x{:X}'.format(off))
    os.makedirs(os.path.dirname(target), exist_ok=True)
    tmp = target + '.incomplete'
    if os.path.exists(tmp):
        raise ValueError('Partial output exists; remove it manually after checking: ' + tmp)
    try:
        left = hashlib.sha256()
        right = hashlib.sha256()
        with open(source, 'rb') as inp, open(tmp, 'xb') as out:
            inp.seek(HEADER_SIZE)  # Explicitly SKIP imageUSB's metadata header.
            copy_n(inp, out, off, left)
            out.write(candidate)
            inp.seek(HEADER_SIZE + off + count)
            copy_n(inp, out, EXPECTED_RAW_SIZE - (off + count), right)
            out.flush()
            os.fsync(out.fileno())
        if os.path.getsize(tmp) != EXPECTED_RAW_SIZE:
            raise ValueError('Output size mismatch')
        with open(tmp, 'rb') as f:
            f.seek(510)
            if f.read(2) != b'\x55\xaa':
                raise ValueError('Output MBR verification failed')
            f.seek(off)
            if digest(f.read(count)) != EXPECTED_CANDIDATE_SHA:
                raise ValueError('Output A2 checksum failed')
        if sha256_range(tmp, 0, off) != left.digest():
            raise ValueError('Bytes before A2 do not match original')
        tail_offset = off + count
        if sha256_range(tmp, tail_offset, EXPECTED_RAW_SIZE-tail_offset) != right.digest():
            raise ValueError('Bytes after A2 do not match original')
        os.replace(tmp, target)
    except Exception:
        print('WARNING: Output validation failed. Partial output may remain at:', tmp)
        raise
    print('\nSUCCESS: Patched RAW full-card image ready.')
    print('  Original input backup untouched: YES')
    print('  Metadata header excluded from RAW output: YES')
    print('  Bytes outside A2 boot partition unchanged: PASS')
    print('  Candidate installed in output image: PASS')
    print('  Output:', target)
    print('  Size:', os.path.getsize(target))
    print('Do not flash until you review the target drive and post-image verification settings.')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit('STOP: {}'.format(e))
