"""One virtual RS485 bus for several virtual boards.

Connects to the running virtual boards (build/vboard_<board>.exe, each at
address 1 on its own port), gives each the address of its board type (io16 1,
tc4 2, ui2 3, bat1 5, ac2 6, dc3 7, fresh2 11, level16 12) by writing holding
register 100, then serves them all on
one TCP port: every request goes to every board, and the one whose address
matches answers, just like a real bus.

    python vbus_hub.py            listen on 127.0.0.1:5020
"""
import selectors
import socket
import struct
import sys
import time

BOARDS = [(5021, 1), (5022, 2), (5023, 3), (5025, 5), (5026, 6), (5027, 7), (5028, 12), (5029, 11)]
LISTEN = int(sys.argv[1]) if len(sys.argv) > 1 else 5020


def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


def frame(addr, pdu):
    f = bytes([addr]) + pdu
    return f + struct.pack("<H", crc16(f))


boards = []
for port, addr in BOARDS:
    try:
        s = socket.create_connection(("127.0.0.1", port), timeout=2)
    except OSError:
        print(f"no virtual board on port {port}, skipped")
        continue
    time.sleep(0.05)
    if addr != 1:
        s.sendall(frame(1, struct.pack(">BHH", 6, 100, addr)))   # holding 100 = new address
        time.sleep(0.1)
        s.recv(64)
    s.setblocking(False)
    boards.append(s)
    print(f"port {port}: board now at address {addr}")

srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", LISTEN))
srv.listen(1)
print(f"virtual bus on 127.0.0.1:{LISTEN} ({len(boards)} boards)")

sel = selectors.DefaultSelector()
for b in boards:
    sel.register(b, selectors.EVENT_READ, "board")
sel.register(srv, selectors.EVENT_READ, "listen")
client = None
while True:
    for key, _ in sel.select():
        s = key.fileobj
        if key.data == "listen":
            if client:
                sel.unregister(client)
                client.close()
            client, _ = srv.accept()
            client.setblocking(False)
            sel.register(client, selectors.EVENT_READ, "client")
            print("program connected")
            continue
        try:
            data = s.recv(4096)
        except OSError:
            data = b""
        if key.data == "client":
            if not data:
                sel.unregister(client)
                client.close()
                client = None
                print("program disconnected")
                continue
            for b in boards:
                b.sendall(data)
        elif data and client:
            client.sendall(data)
