"""Phone-side ADB daemon double for nbt_usblink's host tests (pure Python, no ADB install needed).

Listens on 127.0.0.1 (prints "PORT <n>"); each TCP connection stands for one USB attach of the head unit.
Behaves like adbd for what usblink uses and is strict about the rules a real phone relies on:
  - header magic and checksums, payload sizes within the negotiated maximum;
  - AUTH: random 20-byte token, PKCS#1 v1.5 SHA-1 signature checked against the authorized keys; an offered
    RSAPUBLICKEY is decoded from Android's format (and its n0inv and rr checked), then approved or not;
  - OPEN "tcp:<port>" connects to 127.0.0.1:<port> like adbd, CLSE when nothing listens;
  - at most one unacknowledged WRTE per stream in each direction (a second one is a VIOLATION, exit status 3);
  - payloads that end on a full 64-byte packet are reported as ZLP-NEEDED (usblink avoids them).
Options: --keys FILE (authorized keys, one Android public key per line; appended on approval), --deny (never approve),
--max N (device max payload, default 1 MiB), --once (exit after the first connection ends).
Prints one event per line: AUTH-OK, PROMPT, APPROVED, DENIED, ONLINE, OPEN-OK, OPEN-REFUSED, CLOSED, VIOLATION.
"""
import argparse, base64, os, random, socket, struct, sys, threading

A_CNXN, A_AUTH, A_OPEN, A_OKAY, A_CLSE, A_WRTE = 0x4E584E43, 0x48545541, 0x4E45504F, 0x59414B4F, 0x45534C43, 0x45545257
DIGEST_INFO = bytes.fromhex("3021300906052b0e03021a05000414")

ap = argparse.ArgumentParser()
ap.add_argument("--keys", required=True)
ap.add_argument("--deny", action="store_true")
ap.add_argument("--max", type=int, default=1 << 20)
ap.add_argument("--once", action="store_true")
args = ap.parse_args()
lock = threading.Lock()
violations = []


def say(*a):
    with lock:
        print(*a, flush=True)


def violation(text):
    violations.append(text)
    say("VIOLATION", text)


def decode_android_key(line):
    """Android's RSAPublicKey: len(words), n0inv, n[len], rr[len], e — all little-endian u32. Returns (n, e)."""
    blob = base64.b64decode(line.split()[0])
    words, n0inv = struct.unpack_from("<II", blob, 0)
    if len(blob) != 8 + 8 * words + 4:
        raise ValueError("size")
    n = int.from_bytes(blob[8:8 + 4 * words], "little")
    rr = int.from_bytes(blob[8 + 4 * words:8 + 8 * words], "little")
    e, = struct.unpack_from("<I", blob, 8 + 8 * words)
    if ((n % (1 << 32)) * n0inv + 1) % (1 << 32) != 0:
        raise ValueError("n0inv")
    if rr != pow(2, 2 * 32 * words, n):
        raise ValueError("rr")
    return n, e


def verify(n, e, token, sig):
    k = (n.bit_length() + 7) // 8
    if len(sig) != k:
        return False
    em = pow(int.from_bytes(sig, "big"), e, n).to_bytes(k, "big")
    return em == b"\x00\x01" + b"\xff" * (k - 3 - len(DIGEST_INFO) - 20) + b"\x00" + DIGEST_INFO + token


def authorized():
    try:
        with open(args.keys) as f:
            return [l.strip() for l in f if l.strip()]
    except FileNotFoundError:
        return []


class Conn:
    def __init__(self, sock):
        self.sock, self.wlock = sock, threading.Lock()
        self.host_max = 4096
        self.streams = {}   # device id -> Stream
        self.next_id = 100

    def send(self, cmd, a0, a1, data=b""):
        h = struct.pack("<6I", cmd, a0, a1, len(data), sum(data) & 0xFFFFFFFF, cmd ^ 0xFFFFFFFF)
        with self.wlock:
            # split into odd pieces, like USB transfers arriving at different times
            blob, i = h + data, 0
            while i < len(blob):
                step = random.choice((1, 7, 24, 500, 4096, 70000))
                self.sock.sendall(blob[i:i + step]); i += step

    def recv_exact(self, n):
        b = b""
        while len(b) < n:
            c = self.sock.recv(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def read(self):
        h = self.recv_exact(24)
        cmd, a0, a1, ln, crc, magic = struct.unpack("<6I", h)
        if magic != cmd ^ 0xFFFFFFFF:
            violation("magic")
            raise EOFError
        data = self.recv_exact(ln) if ln else b""
        if crc and crc != sum(data) & 0xFFFFFFFF:
            violation("checksum")
        return cmd, a0, a1, data

    def run(self):
        cmd, a0, a1, data = self.read()
        if cmd != A_CNXN or not data.startswith(b"host::"):
            violation("first message %08x" % cmd); return
        self.host_max = min(a1, args.max)
        token = os.urandom(20)
        self.send(A_AUTH, 1, 0, token)
        online = False
        while not online:
            cmd, a0, a1, data = self.read()
            if cmd != A_AUTH:
                violation("before auth %08x" % cmd); return
            if a0 == 2:
                ok = False
                for line in authorized():
                    n, e = decode_android_key(line)
                    ok = ok or verify(n, e, token, data)
                if ok:
                    say("AUTH-OK"); online = True
                else:
                    token = os.urandom(20)
                    self.send(A_AUTH, 1, 0, token)
            elif a0 == 3:
                line = data.rstrip(b"\0").decode()
                try:
                    decode_android_key(line)
                except Exception as ex:
                    violation("public key: %s" % ex); return
                say("PROMPT", line.split()[1] if len(line.split()) > 1 else "")
                if args.deny:
                    say("DENIED")
                    continue  # the real phone just keeps waiting
                with open(args.keys, "a") as f:
                    f.write(line + "\n")
                say("APPROVED"); online = True
        self.send(A_CNXN, 0x01000001, args.max, b"device::ro.product.name=double;features=shell_v2\0")
        say("ONLINE", self.host_max)
        while True:
            cmd, a0, a1, data = self.read()
            if cmd in (A_WRTE, A_OPEN, A_AUTH, A_CNXN) and len(data) > self.host_max:
                violation("payload %d > %d" % (len(data), self.host_max))
            if cmd == A_OPEN:
                self.open(a0, data.rstrip(b"\0").decode())
            elif cmd == A_WRTE:
                if len(data) % 64 == 0 and data:
                    say("ZLP-NEEDED", len(data))
                s = self.streams.get(a1)
                if not s or s.host_id != a0:
                    violation("WRTE to unknown stream"); continue
                if s.unacked_in:
                    violation("second WRTE before OKAY on stream %d" % a1)
                s.unacked_in = True
                try:
                    s.sock.sendall(data)
                except OSError:
                    pass
                s.unacked_in = False
                self.send(A_OKAY, s.id, s.host_id)
            elif cmd == A_OKAY:
                s = self.streams.get(a1)
                if s:
                    s.acked.set()
            elif cmd == A_CLSE:
                s = self.streams.pop(a1, None)
                if s:
                    say("CLOSED", s.id, "by-host"); s.shut()
            else:
                violation("command %08x" % cmd)

    def open(self, host_id, service):
        if not service.startswith("tcp:"):
            self.send(A_CLSE, 0, host_id); return
        try:
            c = socket.create_connection(("127.0.0.1", int(service[4:])), timeout=2)
            c.settimeout(None)
        except OSError:
            say("OPEN-REFUSED", service)
            self.send(A_CLSE, 0, host_id); return
        self.next_id += 1
        s = Stream(self, self.next_id, host_id, c)
        self.streams[s.id] = s
        say("OPEN-OK", service, s.id)
        self.send(A_OKAY, s.id, host_id)
        threading.Thread(target=s.pump, daemon=True).start()


class Stream:
    def __init__(self, conn, sid, host_id, sock):
        self.conn, self.id, self.host_id, self.sock = conn, sid, host_id, sock
        self.acked = threading.Event()
        self.unacked_in = False

    def pump(self):
        while True:
            try:
                b = self.sock.recv(random.choice((100, 4096, 65536, 200000)))
            except OSError:
                b = b""
            if not b:
                if self.conn.streams.pop(self.id, None):
                    say("CLOSED", self.id, "by-phone-app")
                    try:
                        self.conn.send(A_CLSE, self.id, self.host_id)
                    except OSError:
                        pass
                return
            for i in range(0, len(b), self.conn.host_max):
                self.acked.clear()
                try:
                    self.conn.send(A_WRTE, self.id, self.host_id, b[i:i + self.conn.host_max])
                except OSError:
                    return
                if not self.acked.wait(10):
                    violation("no OKAY from host on stream %d" % self.id); return

    def shut(self):
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()


srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 0))
srv.listen(4)
say("PORT", srv.getsockname()[1])
while True:
    c, _ = srv.accept()
    say("ATTACHED")
    conn = Conn(c)
    try:
        conn.run()
    except (EOFError, OSError):
        pass
    for s in list(conn.streams.values()):
        s.shut()
    c.close()
    say("DETACHED")
    if args.once:
        break
sys.exit(3 if violations else 0)
