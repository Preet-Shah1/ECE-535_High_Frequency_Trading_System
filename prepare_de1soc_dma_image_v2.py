#!/usr/bin/env python3
"""Validate an original DE1-SoC whole-card image and build a patched clone.

Does not access physical disks. Run with Windows Python 3. Never overwrites the input.
"""
import argparse
import hashlib
import os
import shutil
import struct
import sys
from pathlib import Path

SECTOR = 512
EXPECTED_DISK_BYTES = 15_931_539_456  # Linux /proc/partitions reports whole 1-KiB blocks
EXPECTED_OLD_PART_SHA = '1c4265adb9d09a9e626681ca518c15b5868d406fa3f1924883e39d891a95a413'
EXPECTED_NEW_PART_SHA = '03fb6d586ec7aceba7f5d7509f39a31a9c5e2602d8e9913a3af082a7f3a9b965'
EXPECTED_NEW_SPL_SHA = '2ccffc8c0ced925635fbf6afa89167fe08f984ae23e4d012c35c71bef55714ab'
CHUNK = 8 * 1024 * 1024


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fail(message):
    raise RuntimeError(message)


def read_at(file, pos, count):
    file.seek(pos)
    result = file.read(count)
    if len(result) != count:
        fail('Short read at byte offset %d' % pos)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--backup', required=True, type=Path, help='Original FULL SD-card image')
    p.add_argument('--candidate', required=True, type=Path, help='1 MiB candidate boot-partition image')
    p.add_argument('--output', required=True, type=Path, help='New FULL SD-card image to create')
    args = p.parse_args()
    original, candidate_path, output = (x.expanduser().resolve() for x in
                                         (args.backup, args.candidate, args.output))
    if not original.is_file() or not candidate_path.is_file():
        fail('Missing input file. Check --backup and --candidate paths.')
    if output == original or output == candidate_path:
        fail('Output must be distinct from both input files.')
    if output.exists():
        fail('Output already exists. Refusing to overwrite: ' + str(output))
    if not output.parent.is_dir():
        fail('Output directory does not exist: ' + str(output.parent))
    disk_size = original.stat().st_size
    # /proc/partitions reports 1-KiB blocks, so a card with an odd number
    # of 512-byte sectors may have one additional sector beyond that estimate.
    if disk_size not in (EXPECTED_DISK_BYTES, EXPECTED_DISK_BYTES + SECTOR):
        fail('Unexpected full-card image size: %d (expected %d or %d). Stop and inspect.' %
             (disk_size, EXPECTED_DISK_BYTES, EXPECTED_DISK_BYTES + SECTOR))
    print('Full image size: %d bytes (%d sectors)' % (disk_size, disk_size // SECTOR))
    if candidate_path.stat().st_size != 1_048_576:
        fail('Candidate must be a 1 MiB boot-PARTITION image.')
    candidate = candidate_path.read_bytes()
    if sha(candidate) != EXPECTED_NEW_PART_SHA:
        fail('Candidate SHA-256 differs from validated build.')
    if sha(candidate[:0x40000]) != EXPECTED_NEW_SPL_SHA:
        fail('Candidate preloader SHA-256 mismatch.')
    for i in range(4):
        if struct.unpack_from('<I', candidate, i * 0x10000 + 0x40)[0] != 0x31305341:
            fail('Invalid preloader magic in slot %d' % i)

    with original.open('rb') as f:
        mbr = read_at(f, 0, 512)
        if mbr[510:512] != b'\x55\xaa':
            fail('MBR signature absent; NOT patching.')
        entries = []
        for i in range(4):
            e = mbr[446 + i * 16:446 + (i + 1) * 16]
            typ = e[4]
            start, nsectors = struct.unpack_from('<II', e, 8)
            if typ:
                entries.append((i + 1, typ, start, nsectors))
        print('MBR partition entries:')
        for i, typ, start, nsectors in entries:
            print('  slot %d: type 0x%02X, LBA %d, sectors %d' % (i, typ, start, nsectors))
        bootparts = [(i, typ, start, nsectors) for i, typ, start, nsectors in entries if typ == 0xA2]
        if len(bootparts) != 1:
            fail('Expected exactly one 0xA2 Cyclone V boot partition; found %d' % len(bootparts))
        slot, typ, start, nsectors = bootparts[0]
        if nsectors != 2048 or slot != 3:
            fail('Expected 0xA2 partition in MBR slot 3, exactly 2048 sectors (1 MiB).')
        offset = start * SECTOR
        if any(start_lba + sector_count > disk_size // SECTOR for _, _, start_lba, sector_count in entries):
            fail('An MBR partition runs beyond the disk image.')
        if offset + len(candidate) > disk_size:
            fail('Partition runs beyond the disk image.')
        old_boot = read_at(f, offset, len(candidate))
        if sha(old_boot) != EXPECTED_OLD_PART_SHA:
            fail('Original boot partition does NOT match the verified board backup. Stop.')
        if candidate[0x40000:] != old_boot[0x40000:]:
            fail('Candidate altered original U-Boot region. Stop.')
        if struct.unpack_from('>I', old_boot, 0x40000)[0] != 0x27051956:
            fail('Existing U-Boot header not at expected location.')
        print('Original full image size: %d bytes' % disk_size)
        print('A2 boot partition: MBR slot %d, LBA %d, byte offset %d' % (slot, start, offset))
        print('Original A2 SHA-256: PASS')
        print('Candidate image SHA-256: PASS')
        print('Existing U-Boot preserved: PASS')

    free = shutil.disk_usage(str(output.parent)).free
    if free < disk_size + 256 * 1024 * 1024:
        fail('Insufficient space for a second full image: %d free, need >%d' % (free, disk_size))
    print('Creating patched FULL disk image (original will remain unchanged):')
    print('  ' + str(output))
    try:
        with original.open('rb') as src, output.open('xb') as dst:
            while True:
                chunk = src.read(CHUNK)
                if not chunk:
                    break
                dst.write(chunk)
        with output.open('r+b') as dst:
            dst.seek(offset)
            dst.write(candidate)
            dst.flush()
            os.fsync(dst.fileno())
        if output.stat().st_size != disk_size:
            fail('Patched disk image has wrong size.')
        with output.open('rb') as f:
            if read_at(f, 0, 512) != mbr:
                fail('Partition table changed.')
            if sha(read_at(f, offset, 1_048_576)) != EXPECTED_NEW_PART_SHA:
                fail('Patched boot partition hash mismatch.')
        with original.open('rb') as orig, output.open('rb') as patched:
            # Compare only unmodified data, so we can establish no accidental changes.
            for left, right in ((0, offset), (offset + len(candidate), disk_size)):
                orig.seek(left)
                patched.seek(left)
                remaining = right - left
                while remaining:
                    n = min(CHUNK, remaining)
                    if orig.read(n) != patched.read(n):
                        fail('Unexpected modification outside A2 partition at byte %d' % (left + (right-left-remaining)))
                    remaining -= n
    except Exception:
        print('ERROR: Output may be incomplete or invalid:', output, file=sys.stderr)
        raise
    print('\nSUCCESS: Patched full-card image ready.')
    print('MBR and ALL bytes outside the 1 MiB A2 partition: IDENTICAL')
    print('Replacement A2 partition SHA-256: ' + EXPECTED_NEW_PART_SHA)
    print('Original backup left unchanged.')
    print('IMPORTANT: This does not confirm boot compatibility. Write only after verifying source and recovery plan.')

if __name__ == '__main__':
    try:
        main()
    except Exception as exc:
        print('STOP: ' + str(exc), file=sys.stderr)
        sys.exit(1)
