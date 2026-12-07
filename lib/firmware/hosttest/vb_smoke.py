"""Quick check of a running virtual board: python vb_smoke.py PORT"""
import socket, struct, sys, time

def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c

def txn(s, pdu, addr=1):
    f = bytes([addr]) + pdu
    f += struct.pack("<H", crc16(f))
    s.sendall(f)
    time.sleep(0.05)
    s.settimeout(0.5)
    r = s.recv(512)
    assert crc16(r) == 0, "bad CRC"
    return r[:-2]

s = socket.create_connection(("127.0.0.1", int(sys.argv[1])))
time.sleep(0.1)
r = txn(s, bytes([4, 0, 100, 0, 4]))
ver, ok, bad, board = struct.unpack(">4H", r[3:11])
print(f"version {ver >> 8}.{ver & 0xFF}  frames ok {ok}  bad {bad}  board type {board}")
if board in (1, 2, 3, 5):                              # the boards with coils (outputs)
    r = txn(s, bytes([15, 0, 0, 0, 7, 1, 0x55]))    # OUT1,3,5,7 on
    print("write coils ->", r.hex(" "))
    time.sleep(0.1)
    r = txn(s, bytes([2, 0, 0, 0, 7]))
    print("discrete inputs (loopback of OUT1-7):", f"{r[3]:07b}"[::-1])
if board == 2:
    r = txn(s, bytes([4, 0, 1, 0, 12]))
    v = struct.unpack(">12h", r[3:27])
    print("TC 0.1C:", v[0:4], "faults:", v[4:8], "CJ 0.01C:", v[8:12])
if board == 4:
    for _ in range(6):
        time.sleep(5)
        r = txn(s, bytes([4, 0, 0, 0, 12]))
        v = struct.unpack(">12H", r[3:27])
        print(f"wet {v[0]:08b}  fault {v[1]:08b}  changing {v[2]:08b}  level {v[3]}  raw {v[4:12]}")
if board == 3:
    line = b"Hello from the app  "
    regs = [line[i] << 8 | line[i + 1] for i in range(0, 20, 2)]
    pdu = bytes([16, 0, 10, 0, 10, 20]) + b"".join(struct.pack(">H", x) for x in regs)
    print("write display 1 line 1 ->", txn(s, pdu).hex(" "))
    r = txn(s, bytes([3, 0, 10, 0, 10]))
    print("read back:", bytes(r[3:23]).decode())
    for _ in range(3):
        time.sleep(3)
        r = txn(s, bytes([4, 0, 0, 0, 14]))
        v = struct.unpack(">14h", r[3:31])
        print(f"buttons {v[0] & 0xFFFF:010b}  enc {v[1]} {v[2]}  presses b1 {v[3]} b8 {v[10]}  status {v[13]}")
if board == 5:
    for _ in range(4):
        time.sleep(4)
        r = txn(s, bytes([4, 0, 0, 0, 14]))
        v = struct.unpack(">14H", r[3:31])
        sx = lambda x: x - 65536 if x > 32767 else x
        print(f"V {v[0]/1000:.3f}  I {sx(v[1])/100:+.2f} A  P {sx(v[2])} W  SoC {v[3]/10:.1f} %  Ah {v[4]/100:.2f}  "
              f"tte {v[5]}  ttf {v[6]}  T {sx(v[7])/10} {sx(v[8])/10}  alarms {v[9]:07b}  status {v[11]:04b}  shunt {sx(v[12])/100} mV")
if board == 6:
    for _ in range(4):
        time.sleep(3)
        r = txn(s, bytes([4, 0, 0, 0, 26]))
        v = struct.unpack(">26H", r[3:55])
        sx = lambda x: x - 65536 if x > 32767 else x
        print(f"status {v[0]:016b}  V {v[1]/10:.1f} {v[2]/10:.1f}  I {v[3]/100:.2f} {v[4]/100:.2f}  N {v[5]/100:.2f}  "
              f"P {sx(v[6])} {sx(v[7])} W  PF {sx(v[10])/1000:.3f} {sx(v[11])/1000:.3f}  f {v[12]/100:.2f}  "
              f"ph {sx(v[13])/10:.1f}  E {v[14] << 16 | v[15]} {v[16] << 16 | v[17]} Wh  sup {v[20]/100:.2f} V  win {v[21]}")
if board == 11:
    for _ in range(8):
        time.sleep(6)
        r = txn(s, bytes([4, 0, 0, 0, 29]))
        v = struct.unpack(">29H", r[3:61])
        sx = lambda x: x - 65536 if x > 32767 else x
        tanks = "  ".join(f"T{n + 1} {sx(v[3 + 8 * n]) / 10:5.1f} mm {v[1 + 8 * n] / 10:3.1f} gal "
                          f"{v[2 + 8 * n] / 10:5.1f} % st {v[7 + 8 * n]:06b}" for n in range(2))
        print(f"status {v[0]:08b}  {tanks}  AUX {v[17]} mV  S5V {v[19]} mV  pitch {sx(v[20]) / 100:+.2f}  "
              f"roll {sx(v[21]) / 100:+.2f}  T {sx(v[25]) / 10:.1f} C  motion {v[27]} mg  LEDs {v[28]:04x}")
