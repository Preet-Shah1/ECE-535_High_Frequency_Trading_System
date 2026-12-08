import socket
import struct
import time

s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("192.168.1.10", 45000))

for i in range(1000):
    payload = struct.pack("<IIII", i, 9950, 9900, 10100)
    s.sendto(payload, ("192.168.1.124", 5008))
    time.sleep(0.01)

print("Sent 1000 UDP packets")
s.close()
