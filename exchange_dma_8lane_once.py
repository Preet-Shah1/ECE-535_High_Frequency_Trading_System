"""One-shot UDP integration test for the FPGA DMA v8 driver (Python 3 on Windows)."""
import socket
import time

FPGA_IP = "192.168.1.123"
PORT = 5005
PRICES = (9950, 10000, 10125, 9000, 11000, 10000, 9999, 10001)
SEQ = 1
payload = "SEQ={},PRICES={}".format(SEQ, ";".join(map(str, PRICES)))
expected = tuple(1 if x < 10000 else 2 if x > 10000 else 0 for x in PRICES)

with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
    sock.settimeout(3.0)
    t0 = time.perf_counter_ns()
    sock.sendto(payload.encode("ascii"), (FPGA_IP, PORT))
    data, addr = sock.recvfrom(1024)
    rtt_us = (time.perf_counter_ns() - t0) / 1000

if addr != (FPGA_IP, PORT):
    raise RuntimeError("Unexpected UDP sender: {}".format(addr))
fields = dict(chunk.split("=", 1) for chunk in data.decode("ascii").split(","))
if "ERROR" in fields:
    raise RuntimeError("FPGA server reported {}".format(fields["ERROR"]))
if int(fields["SEQ"]) != SEQ:
    raise RuntimeError("Sequence mismatch")
actual = tuple(int(x) for x in fields["DECISIONS"].split(";"))
print("Prices:   ", PRICES)
print("Expected: ", expected)
print("FPGA:     ", actual)
print("Match:    ", actual == expected)
print("HPS+DMA processing (us):", int(fields["PROC_NS"]) / 1000)
print("UDP round-trip (us):    ", rtt_us)
if actual != expected:
    raise SystemExit(1)
