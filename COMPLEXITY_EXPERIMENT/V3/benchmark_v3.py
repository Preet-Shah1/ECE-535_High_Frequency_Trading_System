"""Isolated synthetic workload; never connects to a real exchange."""
import argparse
import csv
import socket
import struct
import time
from pathlib import Path

from baseline_benchmark import Oracle as BaselineOracle, workload as baseline_workload, summary


def reset_packets():
    return [(s, 0, 0, 0, 0, 0, 0, 0) for s in range(4)]


def workload(n):
    # Explicitly clear history before every run; exercise edge cases and then
    # reset again so the original randomized workload starts in a known state.
    edge = reset_packets()
    edge.append((0, 2, 0, 0, 0, 0, 500, 1))  # update before snapshot
    edge.append((0, 1, 1, 65535, 100, 100, 65535, 1))
    edge.append((1, 1, 1, 65535, 100, 100, 200, 1))
    for value in (1, 65535, 100, 500, 200, 900, 999, 1000, 12):
        edge.append((0, 2, 0, 0, 0, 0, value, 1))
    edge.extend([
        (0, 2, 0, 0, 0, 0, 0, 1),       # invalid: no history change
        (9, 1, 1, 65535, 100, 100, 3, 1),
        (0, 3, 0, 0, 0, 0, 5, 1),
        (1, 2, 0, 0, 0, 0, 300, 101),   # valid sample, rejected quantity
        (0, 0, 0, 0, 0, 0, 0, 0),
        (0, 2, 0, 0, 0, 0, 8, 1),
        (0, 1, 1, 65535, 100, 100, 42, 1),
    ])
    # Cross the 32-sample boundary and exercise full-width variance.
    edge.extend((0, 2, 0, 0, 0, 0, v, 1)
                for v in [1, 65535] * 20 + [65535] * 33 + [1] * 33)
    for packet in edge + reset_packets():
        yield 'directed', packet
    yield from baseline_workload(n)


class Oracle:
    def __init__(self):
        self.base = BaselineOracle()
        self.history = {}

    def reply(self, words):
        seq, tag, _, _, _, _, sample, _ = words
        symbol, typ = tag & 255, tag >> 8
        if typ == 0 and symbol < 4:
            self.base.books.pop(symbol, None)
            self.history.pop(symbol, None)
            return (seq, 0x8000 | symbol, 0x8000, 0, 0, 0, 0, 0)
        original = self.base.reply(words)
        # The original reply's bid field is nonzero only for valid market data.
        if original[5] == 0:
            return original[:3] + (0, 0, 0, 0, 0)
        previous = self.history.get(symbol, [sample] * 32)
        window = [sample] + previous[:31]
        self.history[symbol] = window
        total = sum(window)
        # Independent exact formula using pairwise differences:
        # sum_{i<j}(xi-xj)^2 = N*sum(xi^2)-sum(xi)^2.
        # Use a separate centered formula in Python, avoiding a quadratic loop.
        centered = sum((32*x - total)**2 for x in window)
        variance_scaled = centered // (32**3 * 65536)
        weighted = (3*sum(window[:16]) + sum(window[16:])) // 64
        return original[:3] + (total // 32, min(window), max(window), weighted, variance_scaled)


def records(n, version=3):
    oracle = Oracle() if version == 3 else BaselineOracle()
    source = workload(n) if version == 3 else baseline_workload(n)
    for seq, (phase, packet) in enumerate(source):
        symbol, typ, *rest = packet
        words = (seq, symbol | (typ << 8), *rest)
        data = struct.pack('<8H', *words)
        expected = struct.pack('<8H', *oracle.reply(words))
        yield seq, phase, data, expected


def vectors(n, directory):
    directory.mkdir(parents=True, exist_ok=True)
    for version in (3,):
        rows = list(records(n, version))
        prefix = sum(phase != 'measured' for _, phase, _, _ in rows)
        path = directory / f'profile_v{version}.bin'
        with path.open('wb') as f:
            f.write(struct.pack('<II', prefix, n))
            for _, _, data, expected in rows:
                f.write(data + expected)
        if version == 3:
            (directory / 'vectors.hex').write_text(''.join(
                data.hex() + expected.hex() + '\n' for _, _, data, expected in rows))
            (directory / 'vector_count.txt').write_text(str(len(rows)) + '\n')
        print(f'V{version}: {len(rows)} vectors ({prefix} directed/warmup, {n} measured)')


def network(args):
    target = (args.ip or ('192.168.1.123' if args.mode == 'arm' else '192.168.1.124'),
              5007 if args.mode == 'arm' else 5008)
    vals = []
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock, args.output.open('w', newline='') as f:
        sock.bind((args.bind, 0))
        sock.settimeout(2)
        writer = csv.writer(f)
        writer.writerow(['seq', 'phase', 'mode', 'request_hex', 'reply_hex', 'expected_hex', 'rtt_us', 'pass'])
        for seq, phase, data, expected in records(args.samples):
            raw = b''
            start = time.perf_counter_ns()
            try:
                sock.sendto(data, target)
                raw, peer = sock.recvfrom(128)
            except OSError as exc:
                writer.writerow([seq, phase, args.mode, data.hex(), raw.hex(), expected.hex(), '', 0])
                raise SystemExit(f'FAIL at {seq}: {exc}; partial CSV saved')
            elapsed = (time.perf_counter_ns() - start) / 1000
            ok = raw == expected and peer == target
            writer.writerow([seq, phase, args.mode, data.hex(), raw.hex(), expected.hex(), elapsed, int(ok)])
            if not ok:
                raise SystemExit(f'FAIL at {seq}: expected={expected.hex()}, got={raw.hex()}, peer={peer}')
            if phase == 'measured':
                vals.append(elapsed)
                if len(vals) % 1000 == 0:
                    print('Completed', len(vals), flush=True)
    print('PASS: all V3 responses matched the independent oracle')
    for k, v in summary(vals).items():
        print(k, ':', v)
    print('Saved:', args.output)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('mode', choices=['arm', 'fpga', 'vectors'])
    p.add_argument('--samples', type=int, default=10000)
    p.add_argument('--bind', default='192.168.1.10')
    p.add_argument('--ip')
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    if not 1 <= args.samples <= 60000:
        p.error('samples must be 1..60000')
    if args.mode == 'vectors':
        vectors(args.samples, args.output)
    else:
        network(args)


if __name__ == '__main__':
    main()
