import socket
import struct

s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("192.168.1.10", 45000))
s.settimeout(2)

payload = struct.pack("<IIII", 1, 9950, 9900, 10100)

print("TX:", payload.hex())

s.sendto(payload, ("192.168.1.124", 5008))

try:
    data, addr = s.recvfrom(2048)
    print("Source:", addr)
    print("RX:", data.hex())
    print("PASS" if data == payload else "FAIL: mismatch")
except socket.timeout:
    print("FAIL: No UDP response")

s.close()
