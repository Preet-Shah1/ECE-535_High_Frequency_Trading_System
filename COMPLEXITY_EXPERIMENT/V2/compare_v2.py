"""Compare complete validated paired V2 runs."""
import argparse
import csv
import math
from benchmark_v2 import records, summary

p = argparse.ArgumentParser()
p.add_argument('arm')
p.add_argument('fpga')
p.add_argument('--samples', type=int, default=10000)
a = p.parse_args()
expected = list(records(a.samples))
results = []
for filename, mode in [(a.arm, 'arm'), (a.fpga, 'fpga')]:
    with open(filename, newline='') as f:
        rows = list(csv.DictReader(f))
    if len(rows) != len(expected):
        raise SystemExit(f'FAIL: {mode} row count {len(rows)} != {len(expected)}')
    values = []
    for row, (seq, phase, req, reply) in zip(rows, expected):
        if (row['seq'], row['phase'], row['mode'], row['request_hex'], row['reply_hex'], row['expected_hex'], row['pass']) != (str(seq), phase, mode, req.hex(), reply.hex(), reply.hex(), '1'):
            raise SystemExit(f'FAIL: {mode} row {seq} mismatch')
        if phase == 'measured':
            value = float(row['rtt_us'])
            if not math.isfinite(value) or value <= 0:
                raise SystemExit(f'FAIL: invalid RTT at {seq}')
            values.append(value)
    results.append(summary(values))
x, y = results
print('PASS: identical V2 requests and replies:', len(expected))
print('ARM:', x)
print('FPGA:', y)
print('Mean speedup:', x['mean'] / y['mean'])
print('Latency reduction %:', 100 * (1 - y['mean'] / x['mean']))
