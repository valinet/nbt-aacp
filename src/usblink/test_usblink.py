"""Host tests for nbt_usblink (the real agent built for Linux, its "USB" a TCP link to adbd_double.py).

    python3 src/usblink/test_usblink.py [path/to/nbt_usblink-host]

Builds the host binary when no path is given. A test listener stands for the phone app and an echo server for
the head unit's sshd. Scenarios: first approval, signed reconnect, refused approval, phone listener absent yet, two
streams at once with large transfers, switching off, Android Auto leaving "running", and a garbled phone.
"""
import os, random, socket, struct, subprocess, sys, tempfile, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        failures.append(what)


TOOLS = HERE.parents[1] / "tools"


def make_key(tmp):
    path = tmp / "usblink.key"
    subprocess.run([sys.executable, str(TOOLS / "usblink_keygen.py"), str(path)],
                   check=True, capture_output=True)
    return path.read_text()


class Echo:
    """The head unit's sshd: echoes, and reports how many connections it saw."""
    def __init__(self):
        self.srv = socket.socket(); self.srv.bind(("127.0.0.1", 0)); self.srv.listen(8)
        self.port, self.count = self.srv.getsockname()[1], 0
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while True:
            try:
                c, _ = self.srv.accept()
            except OSError:
                return
            self.count += 1
            threading.Thread(target=self.echo, args=(c,), daemon=True).start()

    @staticmethod
    def echo(c):
        c.sendall(b"SSH-2.0-double\r\n")
        while True:
            b = c.recv(65536)
            if not b:
                break
            c.sendall(b)
        c.close()


class PhoneListener:
    """The listener on the phone: keeps greeted standby sockets, claims them with SSH\\n."""
    def __init__(self, port=0):
        self.srv = socket.socket(); self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.srv.bind(("127.0.0.1", port)); self.srv.listen(8)
        self.port = self.srv.getsockname()[1]
        self.ready, self.lock, self.greetings = [], threading.Lock(), []
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while True:
            try:
                c, _ = self.srv.accept()
            except OSError:
                return
            c.settimeout(5)
            line = b""
            try:
                while not line.endswith(b"\n"):
                    line += c.recv(1)
            except OSError:
                c.close(); continue
            self.greetings.append(line.decode())
            with self.lock:
                self.ready.append(c)

    def claim(self, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            with self.lock:
                if self.ready:
                    c = self.ready.pop(0); break
            time.sleep(0.05)
        else:
            return None
        c.sendall(b"SSH\n")
        reply = b""
        while len(reply) < 3:
            reply += c.recv(3 - len(reply))
        if reply != b"OK\n":
            return None
        banner = b""
        while not banner.endswith(b"\r\n"):
            banner += c.recv(1)
        return c

    def close(self):
        self.srv.close()


def roundtrip(c, size):
    data = os.urandom(size)
    got = bytearray()
    def reader():
        while len(got) < size:
            b = c.recv(1 << 20)
            if not b:
                break
            got.extend(b)
    t = threading.Thread(target=reader); t.start()
    i = 0
    while i < size:
        step = random.choice((1, 63, 64, 512, 4096, 65536, 100000))
        c.sendall(data[i:i + step]); i += step
    t.join(60)
    return bytes(got) == data


class Rig:
    def __init__(self, tmp, binary, deny=False, approve_ms=None, phone_port=None, aa_file=None, keys=None):
        self.tmp = tmp
        self.pkg, self.ram = tmp / "pkg", tmp / "ram"
        self.pkg.mkdir(parents=True, exist_ok=True); self.ram.mkdir(exist_ok=True)
        self.keys = keys or tmp / "adb_keys"
        cmd = [sys.executable, "-u", str(HERE / "adbd_double.py"), "--keys", str(self.keys)] + (["--deny"] if deny else [])
        self.adbd = subprocess.Popen(cmd, stdout=subprocess.PIPE, text=True)
        self.events, self.elock = [], threading.Lock()
        first = self.adbd.stdout.readline().split()
        self.adb_port = int(first[1])
        threading.Thread(target=self.collect, daemon=True).start()
        self.echo = Echo()
        env = dict(os.environ, UL_PKG=str(self.pkg), UL_RAM=str(self.ram), UL_TEST_ADB_PORT=str(self.adb_port),
                   UL_SSH_PORT=str(self.echo.port), UL_PHONE_PORT=str(phone_port))
        if approve_ms:
            env["UL_APPROVE_MS"] = str(approve_ms)
        if aa_file:
            env["UL_AA_STATE"] = str(aa_file)
        self.agent = subprocess.Popen([str(binary)], env=env)

    def collect(self):
        for line in self.adbd.stdout:
            with self.elock:
                self.events.append(line.strip())

    def saw(self, prefix, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            with self.elock:
                if any(e.startswith(prefix) for e in self.events):
                    return True
            time.sleep(0.05)
        return False

    def state(self):
        try:
            return dict(l.split("=", 1) for l in (self.ram / "nbt-usblink.state").read_text().split())
        except FileNotFoundError:
            return {}

    def wait_state(self, want, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if self.state().get("state") == want:
                return True
            time.sleep(0.05)
        return False

    def stop(self):
        self.agent.terminate(); self.agent.wait(5)
        self.adbd.terminate(); self.adbd.wait(5)
        with self.elock:
            return [e for e in self.events if e.startswith("VIOLATION")]


def free_port():
    s = socket.socket(); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p


def run(tmp):
    if len(sys.argv) > 1:
        binary = Path(sys.argv[1])
    else:
        binary = tmp / "nbt_usblink"
        subprocess.run(["gcc", "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror", "-o", str(binary),
                        str(HERE / "nbt_usblink.c"), str(HERE / "ul_adb.c"), str(HERE / "ul_rsa.c"), "-lpthread"], check=True)
    key = make_key(tmp)

    # 1. off: no marker, nothing happens even with a phone
    kp = free_port(); listener = PhoneListener(kp)
    (tmp / "a").mkdir()
    r = Rig(tmp / "a", binary, phone_port=kp)
    time.sleep(1.5)
    check(r.wait_state("off"), "without usblink-on the agent stays off")
    check(not r.saw("ATTACHED", 1), "and never attaches")
    (r.pkg / "usblink-on").touch()
    check(r.wait_state("no_key"), "marker without key: no_key")
    (r.pkg / "usblink.key").write_text(key)
    check(r.saw("PROMPT", 10), "first connection offers the key (phone asks to allow USB debugging)")
    check(r.saw("APPROVED") and r.wait_state("online"), "after approval the link is online")
    deadline = time.monotonic() + 10
    while len(listener.greetings) < 2 and time.monotonic() < deadline:
        time.sleep(0.05)
    check(len(listener.greetings) == 2, "exactly two standby streams before the first claim")
    c = listener.claim()
    check(c is not None, "the listener claims it: SSH -> OK and the sshd banner arrives")
    check(listener.greetings and listener.greetings[0].startswith("USBLINK1 "), "greeting names the protocol: %r" % (listener.greetings[:1],))
    check(c is not None and roundtrip(c, 3 * 1024 * 1024 + 17), "3 MiB both ways arrive intact")
    c2 = listener.claim()
    check(c2 is not None and roundtrip(c2, 300000), "a second simultaneous stream works")
    check(r.echo.count == 2, "each claimed stream is one sshd connection")
    st = r.state()
    check(st.get("streams") in ("1", "2"), "state file counts streams: %s" % st)
    c.close()
    check(r.saw("CLOSED", 5), "closing on the phone closes the head unit side")
    (r.pkg / "usblink-on").unlink()
    check(r.wait_state("off", 5), "removing usblink-on ends the session")
    check(r.saw("DETACHED", 5), "and releases the phone")
    check("session ended: switched off" in (r.ram / "nbt-usblink.log").read_text(), "shutdown reason is logged")
    v = r.stop(); listener.close()
    check(not v, "no protocol violations: %s" % v)
    check(not any(e.startswith("ZLP-NEEDED") for e in r.events), "no WRTE ends on a full USB packet")

    # 2. reconnect with the approved key: signature accepted, no prompt
    kp = free_port(); listener = PhoneListener(kp)
    (tmp / "b").mkdir()
    r = Rig(tmp / "b", binary, phone_port=kp, keys=tmp / "a" / "adb_keys")
    (r.pkg / "usblink-on").touch(); (r.pkg / "usblink.key").write_text(key)
    check(r.saw("AUTH-OK", 10), "approved key: the signature is accepted")
    check(not r.saw("PROMPT", 1), "no second prompt")
    c = listener.claim()
    check(c is not None and roundtrip(c, 65536 * 3), "data flows after a signed reconnect")
    v = r.stop(); listener.close()
    check(not v, "no violations: %s" % v)

    # 3. the phone does not approve: give up after the wait and do not ask again at once
    kp = free_port()
    (tmp / "c").mkdir()
    r = Rig(tmp / "c", binary, deny=True, approve_ms=1500, phone_port=kp)
    (r.pkg / "usblink-on").touch(); (r.pkg / "usblink.key").write_text(key)
    check(r.saw("PROMPT", 10), "unapproved: the key is offered once")
    check(r.wait_state("not_approved", 8), "then the agent gives up: not_approved")
    with r.elock:
        prompts = sum(e.startswith("PROMPT") for e in r.events)
    time.sleep(3)
    with r.elock:
        prompts2 = sum(e.startswith("PROMPT") for e in r.events)
    check(prompts == prompts2 == 1, "and does not ask again right away (%d, %d)" % (prompts, prompts2))
    r.stop()

    # 4. phone listener absent yet: refused streams, then a listener appears
    kp = free_port()
    (tmp / "d").mkdir()
    r = Rig(tmp / "d", binary, phone_port=kp, keys=tmp / "a" / "adb_keys")
    (r.pkg / "usblink-on").touch(); (r.pkg / "usblink.key").write_text(key)
    check(r.saw("OPEN-REFUSED", 10), "without the phone tool the phone refuses the stream")
    time.sleep(2)
    check("the phone listener refused standby stream" in (r.ram / "nbt-usblink.log").read_text(), "phone listener refusal is logged")
    with r.elock:
        refused = sum(e.startswith("OPEN-REFUSED") for e in r.events)
    check(refused <= 4, "retries are paced (%d in about 3 s)" % refused)
    listener = PhoneListener(kp)
    c = listener.claim(10)
    check(c is not None and roundtrip(c, 1000), "once the phone tool listens, a stream arrives within seconds")
    v = r.stop(); listener.close()
    check(not v, "no violations: %s" % v)

    # 5. Android Auto gate: attaches only while running, detaches when it stops
    kp = free_port(); listener = PhoneListener(kp)
    (tmp / "e").mkdir()
    aa = tmp / "e" / "nbt-aa-state"
    aa.write_text("state=connecting\nphone=1\nsession=1\nreboot=0\nkind=android\n")
    r = Rig(tmp / "e", binary, phone_port=kp, aa_file=aa, keys=tmp / "a" / "adb_keys")
    (r.pkg / "usblink-on").touch(); (r.pkg / "usblink.key").write_text(key)
    check(r.wait_state("waiting_for_android_auto"), "waits while Android Auto is still connecting")
    check(not r.saw("ATTACHED", 2), "and leaves the phone alone meanwhile")
    stop = threading.Event()
    def refresh(text):
        while not stop.is_set():
            aa.write_text(text); time.sleep(1)
    th = threading.Thread(target=refresh, args=("state=running\nphone=1\nsession=1\nreboot=0\nkind=android\n",), daemon=True); th.start()
    check(r.saw("ATTACHED", 8), "attaches a few seconds after Android Auto runs")
    c = listener.claim()
    check(c is not None and roundtrip(c, 5000), "relays while running")
    stop.set(); th.join()
    aa.write_text("state=draining\nphone=1\nsession=1\nreboot=0\nkind=android\n")
    check(r.saw("DETACHED", 8), "detaches when Android Auto leaves running")
    check(r.wait_state("waiting_for_android_auto", 5)
          and "session ended: Android Auto stopped" in (r.ram / "nbt-usblink.log").read_text(),
          "Android Auto shutdown reason is logged")
    v = r.stop(); listener.close()
    check(not v, "no violations: %s" % v)

    # 6. Invalid ADB packets exercise the consecutive error schedule and the online reset.
    (tmp / "f").mkdir()
    g = socket.socket(); g.bind(("127.0.0.1", 0)); g.listen(2)
    attempts = []
    with g:
        def garbage():
            for i in range(5):
                try:
                    c, _ = g.accept()
                    attempts.append(time.monotonic())
                    with c:
                        c.settimeout(5)
                        c.recv(100)
                        if i == 4:
                            cmd = int.from_bytes(b"CNXN", "little")
                            c.sendall(struct.pack("<6I", cmd, 0x01000000, 4096, 0, 0, cmd ^ 0xffffffff))
                        c.sendall(bytes(200))
                        while c.recv(4096):
                            pass
                except OSError:
                    return
        thread = threading.Thread(target=garbage, daemon=True)
        thread.start()
        env = dict(os.environ, UL_PKG=str(tmp / "f"), UL_RAM=str(tmp / "f"), UL_TEST_ADB_PORT=str(g.getsockname()[1]),
                   UL_SSH_PORT="1", UL_PHONE_PORT="1")
        (tmp / "f" / "usblink-on").touch()
        (tmp / "f" / "usblink.key").write_text(key)
        with subprocess.Popen([str(binary)], env=env) as proc:
            try:
                thread.join(57)
                intervals = [b-a for a, b in zip(attempts, attempts[1:])]
                check(len(intervals) == 4 and all(want - 0.1 <= dt <= want + 2 for want, dt in
                                                  zip((2, 5, 10, 30), intervals)),
                      "consecutive ADB retry timings: %s" % [round(dt, 1) for dt in intervals])
                path = tmp / "f" / "nbt-usblink.log"
                until = time.monotonic() + 3
                while time.monotonic() < until and "ADB retry in 2000 ms" not in path.read_text().splitlines()[-1]:
                    time.sleep(0.05)
                output = path.read_text()
                retries = [int(line.split("ADB retry in ")[1].split()[0])
                           for line in output.splitlines() if "ADB retry in " in line]
                check(retries == [2000, 5000, 10000, 30000, 2000], "online resets the ADB retry delay: %s" % retries)
                check("session ended: ADB protocol error (2)" in output, "protocol failure reason is logged")
            finally:
                proc.terminate()

    # Exercise the shipped Termux listener and its stdin/stdout ProxyCommand.
    adb_port, forward = free_port(), free_port()
    r = Rig(tmp / "phone", binary, phone_port=adb_port, keys=tmp / "a" / "adb_keys")
    (r.pkg / "usblink-on").touch()
    (r.pkg / "usblink.key").write_text(key)
    phone = [sys.executable, str(TOOLS / "usblink_phone.py")]
    with subprocess.Popen(phone + ["--listen", str(forward), "--adb-port", str(adb_port)],
                          stderr=subprocess.PIPE) as listener:
        try:
            check(b"listening" in listener.stderr.readline(), "Termux listener starts")
            check(r.saw("OPEN-OK", 10), "adbd connected to the Termux listener")
            time.sleep(0.15)
            with socket.create_connection(("127.0.0.1", forward), timeout=5) as client:
                check(client.recv(16) == b"SSH-2.0-double\r\n" and roundtrip(client, 20000),
                      "Termux forwarding carries sshd banner and data")
            with subprocess.Popen(phone + ["--proxy", "--proxy-port", str(forward)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE) as proxy:
                try:
                    banner = proxy.stdout.readline()
                    proxy.stdin.write(b"proxy test\n")
                    proxy.stdin.flush()
                    check(banner == b"SSH-2.0-double\r\n" and proxy.stdout.readline() == b"proxy test\n",
                          "Termux ProxyCommand carries sshd banner and data")
                finally:
                    proxy.terminate()
            check(not r.stop(), "the Termux tool causes no ADB violations")
        finally:
            listener.terminate()

    print("%d failure(s)" % len(failures))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="usblink-") as directory:
        run(Path(directory))
