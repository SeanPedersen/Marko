"""Drives a private wlroots compositor: virtual pointer, virtual keyboard and screenshots, over the raw Wayland socket."""
import array, mmap, os, socket, struct, sys, time

class Driver:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX); self.s.connect(os.environ["XDG_RUNTIME_DIR"] + "/" + os.environ["WAYLAND_DISPLAY"])
        self.next, self.buf, self.globals, self.events = 2, b"", {}, []
        self.registry = self.new(); self.send(1, 1, struct.pack("I", self.registry)); self.sync()
        for _, op, a in [e for e in self.events if e[0] == self.registry]:
            name, n = struct.unpack_from("II", a); iface = a[8:8 + n - 1].decode(); self.globals[iface] = (name, struct.unpack_from("I", a, 8 + (n + 3 & ~3))[0])
        self.seat = self.bind("wl_seat", 5)
        self.output = self.bind("wl_output", 1); self.shm = self.bind("wl_shm", 1)
        manager = self.bind("zwlr_virtual_pointer_manager_v1", 1); self.pointer = self.new(); self.send(manager, 0, struct.pack("II", self.seat, self.pointer))
        self.screencopy = self.bind("zwlr_screencopy_manager_v1", 1); self.sync()
    def new(self): self.next += 1; return self.next - 1
    def send(self, obj, op, args=b"", fd=None):
        m = struct.pack("II", obj, (8 + len(args)) << 16 | op) + args
        self.s.sendmsg([m], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [fd]))] if fd is not None else [])
    def bind(self, iface, version):
        name, v = self.globals[iface]; i = self.new(); s = iface.encode() + b"\0"
        self.send(self.registry, 0, struct.pack("II", name, len(s)) + s.ljust(len(s) + 3 & ~3, b"\0") + struct.pack("II", min(v, version), i)); return i
    def pump(self):
        d = self.s.recv(65536)
        if not d: raise SystemExit("compositor gone")
        self.buf += d
        while len(self.buf) >= 8:
            o, h = struct.unpack_from("II", self.buf); n = h >> 16
            if len(self.buf) < n: break
            if o == 1 and h & 65535 == 0: raise SystemExit("protocol error " + repr(self.buf[8:n]))
            self.events.append((o, h & 65535, self.buf[8:n])); self.buf = self.buf[n:]
    def sync(self):
        c = self.new(); self.send(1, 0, struct.pack("I", c))
        while not any(e[0] == c for e in self.events): self.pump()
    def t(self): return int(time.monotonic() * 1000) & 0xFFFFFFFF
    def move(self, x, y): self.send(self.pointer, 1, struct.pack("IIIII", self.t(), int(x), int(y), 1280, 720)); self.send(self.pointer, 4); self.sync()
    def button(self, down, code=0x110): self.send(self.pointer, 2, struct.pack("III", self.t(), code, down)); self.send(self.pointer, 4); self.sync()
    def click(self, x, y, code=0x110): self.move(x, y); self.button(1, code); self.button(0, code)
    def wheel(self, notches):
        self.send(self.pointer, 5, struct.pack("I", 0)); self.send(self.pointer, 7, struct.pack("IIii", self.t(), 0, int(notches * 15 * 256), notches)); self.send(self.pointer, 4); self.sync()
    def keyboard(self, keymap):
        manager = self.bind("zwp_virtual_keyboard_manager_v1", 1); self.kb = self.new(); self.send(manager, 0, struct.pack("II", self.seat, self.kb))
        fd = os.memfd_create("keymap"); os.write(fd, keymap + b"\0"); self.send(self.kb, 0, struct.pack("II", 1, len(keymap) + 1), fd); self.sync()
    def key(self, code, mods=0):
        self.send(self.kb, 2, struct.pack("IIII", mods, 0, 0, 0))
        for state in (1, 0): self.send(self.kb, 1, struct.pack("III", self.t(), code, state))
        self.send(self.kb, 2, struct.pack("IIII", 0, 0, 0, 0)); self.sync()
    def shot(self, path):
        f = self.new(); self.send(self.screencopy, 0, struct.pack("IiI", f, 0, self.output)); self.sync()
        fmt, w, h, stride = struct.unpack("IIII", next(a for o, op, a in self.events if o == f and op == 0))
        fd = os.memfd_create("shot"); os.ftruncate(fd, stride * h); pool, b = self.new(), self.new()
        self.send(self.shm, 0, struct.pack("Ii", pool, stride * h), fd); self.send(pool, 0, struct.pack("IiiiiI", b, 0, w, h, stride, fmt)); self.send(f, 0, struct.pack("I", b))
        while not any(o == f and op in (2, 3) for o, op, _ in self.events): self.pump()
        px = mmap.mmap(fd, stride * h)[:]; out = bytearray(w * h * 3); out[0::3], out[1::3], out[2::3] = px[2::4], px[1::4], px[0::4]
        open(path, "wb").write(b"P6 %d %d 255\n" % (w, h) + out)
