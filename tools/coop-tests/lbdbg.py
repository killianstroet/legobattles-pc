"""Tiny client for the runner's play-mode debug port (127.0.0.1:<port>).

Newline-delimited JSON requests, one JSON reply each (debug_server.cpp).
Test tooling for the unattended co-op sync check; touches only our own
test instances through their loopback debug port.
"""
import json
import socket
import sys
import time


class Dbg:
    def __init__(self, port, timeout=30.0):
        self.port = port
        self.timeout = timeout
        self.s = None
        self.buf = b""

    def connect(self, wait=60.0):
        end = time.time() + wait
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", self.port), timeout=self.timeout)
                return self
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.5)

    def req(self, obj):
        self.s.sendall((json.dumps(obj) + "\n").encode())
        while b"\n" not in self.buf:
            chunk = self.s.recv(1 << 20)
            if not chunk:
                raise ConnectionError("debug port closed")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line)

    def tap(self, x, y, hold=0.15):
        self.req({"cmd": "touch", "x": x, "y": y, "down": True})
        time.sleep(hold)
        self.req({"cmd": "touch", "x": x, "y": y, "down": False})

    def keys(self, mask):
        # DS KEYINPUT: bit clear = pressed. A=0 B=1 Select=2 Start=3 R=4 L=5 U=6 D=7 R=8 L=9
        self.req({"cmd": "keys", "mask": mask})

    def press(self, bit, hold=0.15):
        self.keys(0x3FF & ~(1 << bit))
        time.sleep(hold)
        self.keys(0x3FF)

    def read_u32(self, addr):
        r = self.req({"cmd": "read_mem", "addr": addr, "len": 4})
        return r

    def shot(self, path, engine="A"):
        from PIL import Image
        r = self.req({"cmd": "framebuffer", "engine": engine})
        if "rgb" not in r:
            raise RuntimeError(str(r))
        w, h = r["w"], r["h"]
        img = Image.frombytes("RGB", (w, h), bytes.fromhex(r["rgb"]))
        img.save(path)
        return img


if __name__ == "__main__":
    # lbdbg.py <port> shot <prefix>      -> <prefix>A.png, <prefix>B.png
    # lbdbg.py <port> tap x y
    # lbdbg.py <port> key <bit>
    d = Dbg(int(sys.argv[1])).connect(5)
    op = sys.argv[2]
    if op == "shot":
        d.shot(sys.argv[3] + "A.png", "A")
        d.shot(sys.argv[3] + "B.png", "B")
    elif op == "tap":
        d.tap(int(sys.argv[3]), int(sys.argv[4]))
    elif op == "key":
        d.press(int(sys.argv[3]))
    else:
        print(d.req(json.loads(op)))
