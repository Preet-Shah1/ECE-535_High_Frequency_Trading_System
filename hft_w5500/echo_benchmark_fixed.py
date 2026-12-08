import socket
import time
import struct
import statistics
import argparse
import csv
import math

p = argparse.ArgumentParser()
p.add_argument("ip")
p.add_argument("--port", type=int, default=5008)
p.add_argument("--samples", type=int, default=10000)
p.add_argument("--output", default="udp_echo_results.csv")
args = p.parse_args()

s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("192.168.1.10", 45000))
s.settimeout(1.0)

results = []
failures = 0

for i in range(args.samples + 100):
    payload = struct.pack("<IIII", i, 9950, 9900, 10100)
    start = time.perf_counter_ns()

    try:
        s.sendto(payload, (args.ip, args.port))
        response, source = s.recvfrom(2048)
        elapsed = (time.perf_counter_ns() - start) / 1000

        if response != payload:
            raise ValueError("Payload mismatch")

        if source != (args.ip, args.port):
            raise ValueError("Unexpected response source")

        if i >= 100:
            results.append(elapsed)

    except (socket.timeout, ValueError) as e:
        failures += 1
        print("FAIL", i, e)
        if failures >= 10:
            break

    if (i + 1) % 1000 == 0:
        print("Completed", i + 1)

s.close()

if not results:
    raise SystemExit("No successful responses")

ordered = sorted(results)
mean = statistics.mean(results)

print("\nSuccessful measured packets:", len(results))
print("Failures including warmup:", failures)
print("Mean RTT us:", mean)
print("Median RTT us:", statistics.median(results))
print("P99 RTT us:", ordered[math.ceil(.99*len(ordered))-1])
print("Jitter us:", statistics.pstdev(results))
print("Min RTT us:", min(results))
print("Max RTT us:", max(results))
print("Effective packets/s:", 1e6 / mean)

with open(args.output, "w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["sample", "rtt_us"])
    writer.writerows(enumerate(results))

print("Saved:", args.output)

