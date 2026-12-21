package org.nbtaacp.companion;

import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Base64;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.function.Consumer;
import java.util.zip.ZipFile;

import static org.nbtaacp.companion.Installer.PLUGIN_DIR;
import static org.nbtaacp.companion.Installer.RT_DIR;

public final class HostTests {
    private static final String SLOT_B = RT_DIR + "/slot-b";
    private static final String TARGET = SLOT_B + "/native_service";
    private final Path root;
    private final String python;

    private HostTests(Path root, String python) {
        this.root = root;
        this.python = python;
    }

    public static void main(String[] args) throws Exception {
        HostTests tests = new HostTests(Path.of(args[0]), args[1]);
        tests.slots();
        Operation locked = operation(); locked.commit(); locked.cancel(); locked.check();
        System.out.println("Commit point ignores late cancellation");
        tests.zipIntake();
        ReleaseTests.run(tests.root);
        tests.installAndUninstall();
        tests.writeFailures();
        tests.logsAndReboot();
        tests.guard();
        tests.dryRun();
        tests.usb();
        tests.keys();
        if (System.getenv("LOCAL_RELEASE_ZIP") != null) tests.localRelease(Path.of(System.getenv("LOCAL_RELEASE_ZIP")));
        System.out.println("Host tests passed");
    }

    private static Operation operation() { return new Operation(message -> {}); }

    private ReleaseZip open(String filename) throws IOException {
        try (InputStream file = Files.newInputStream(root.resolve(filename));
             InputStream sums = Files.newInputStream(root.resolve("SHA256SUMS.txt"))) {
            return ReleaseZip.inspect(root, file, filename, sums, operation());
        }
    }

    private void slots() throws Exception {
        int cases = 0;
        for (String running : List.of("a","b","none","disabled","")) {
            for (String selected : List.of("a","b")) {
                for (int flags=0; flags<256; flags++) {
                    final int mask = flags;
                    Exec fake = new Exec() {
                        public Result execute(String cmd, byte[] input, int timeout, Operation op) {
                            int bits = cmd.contains("slot-b") ? mask >> 4 : mask;
                            String reply = cmd.contains("slot-info") ? "running=" + running :
                                    cmd.endsWith("/slot'") ? selected :
                                    cmd.contains("/version") ? ((bits & 8)!=0 ? "1" : "") :
                                    cmd.startsWith("ls ") ? (((bits&1)!=0 ? "libNbtAndroidAutoMain.so " : "") +
                                    ((bits&2)!=0 ? "unproven " : "") + ((bits&4)!=0 ? "proven" : "")) : "";
                            return new Result(0, Installer.ascii(reply), EMPTY);
                        }
                        public void close() {}
                    };
                    Slots state = new Slots(new Installer(fake, operation(), false));
                    expect(state.selected.equals(selected) && state.running.equals(running), "slot identity");
                    expect(state.target.equals(running.equals("a") ? "b" : running.equals("b") ? "a" : selected), "target");
                    for (String name : List.of("a","b")) {
                        int bits = (name.equals("a") ? mask : mask >> 4) & 15;
                        Slots.Card card = name.equals("a") ? state.a : state.b;
                        String expected = (bits&1)==0 ? ((bits&10)==0 ? "EMPTY" : "BROKEN") :
                                (bits&2)!=0 && !running.equals(name) ? "BROKEN" :
                                (bits&6)==4 ? "PROVEN" : running.equals(name) ? "TESTING" : "READY";
                        expect(card.health.name().equals(expected), "slot marks");
                    }
                    cases++;
                }
            }
        }
        System.out.println("Slot reader passed " + cases + " combinations");
    }

    private void zipIntake() throws Exception {
        try (ReleaseZip release = open("release.zip")) {
            expect(release.version.endsWith("+CLEAN") && release.files.size() == 26, "release metadata");
        }
        fails(() -> open("pre-slots.zip"), "before the slots");
        fails(() -> open("bad-target.zip"), "Invalid payload target");
        fails(() -> open("missing.zip"), "Payload missing");
        fails(() -> open("damaged.zip"), "Payload damaged");
        fails(() -> open("link.zip"), "ZIP links");
        fails(() -> open("absolute.zip"), "Unsafe");
        fails(() -> open("drive.zip"), "Unsafe");
        fails(() -> open("traversal.zip"), "Unsafe");
        fails(() -> open("duplicate.zip"), "Unsafe");
        fails(() -> open("size.zip"), "oversized");
        try (InputStream stream = Files.newInputStream(root.resolve("release.zip"))) {
            try (ReleaseZip zip = ReleaseZip.inspect(root, stream, null, null, operation())) { expect(zip.files.size() > 0, "optional sums"); }
        }
        byte[] wrong = Installer.ascii("0".repeat(64) + "  release.zip\n");
        try (InputStream stream = Files.newInputStream(root.resolve("release.zip"))) {
            fails(() -> ReleaseZip.inspect(root, stream, "release.zip", new java.io.ByteArrayInputStream(wrong),
                    operation()), "does not match");
        }
        System.out.println("ZIP checks passed (checksums, missing and old payloads, unsafe entries, oversized entry)");
    }

    private void installAndUninstall() throws Exception {
        Unit unit = unit("automatic");
        try (ReleaseZip release = open("release.zip")) {
            Installer engine = new Installer(unit, operation(), false);
            engine.install(release, CompanionApi.Slot.AUTO, false);
            expect(unit.text(RT_DIR + "/slot").equals("b\n"), "auto selected the non-running slot");
            expect(unit.text(RT_DIR + "/slot-a/running-program").equals("keep\n"), "running slot untouched");
            String path = SLOT_B + "/source";
            expect(unit.commands.contains("cat " + CommandGuard.quote(path+".tmp")), "source read back");
            Slots slots = new Slots(engine);
            expect(slots.a.source==null && slots.b.source.file.equals("release.zip"),"missing and local sources");
            expect(unit.text(path).lines().count()==1 && unit.text(path).endsWith("\n"),"one line of metadata");
            Files.writeString(unit.path(path),"invalid");
            expect(new Slots(engine).b.source==null,"malformed source ignored");
            expect(BuildSource.parse(new String(release.source.encode("old"),StandardCharsets.UTF_8),
                    release.version)==null,"stale source ignored");
            expect(unit.text(SLOT_B + "/version").equals(release.version + "\n"), "slot version written");
            expect(!unit.exists(SLOT_B + "/obsolete") && !unit.exists(SLOT_B + "/unproven") &&
                    !unit.exists(SLOT_B + "/proven"), "removed stale file and marks");
            expect(unit.text(PLUGIN_DIR + "/libNbtAndroidAuto.so").equals("fixture: plugin/libNbtAndroidAuto.so\n"),
                    "new loader");
            expect(unit.text(PLUGIN_DIR + "/NbtAndroidAuto.manifest").equals("fixture: plugin/NbtAndroidAuto.manifest\n"),
                    "new manifest");
            expect(!unit.exists(RT_DIR + "/plugin.old") && !unit.exists(RT_DIR + "/plugin.new"), "plugin staging cleaned");
            expect(unit.commands.stream().anyMatch(c -> c.startsWith("(test ! -d ") && c.split("mv ", -1).length == 3),
                    "single plugin swap command contains two renames");
            expect(unit.text(RT_DIR + "/vid.dpi").equals("100\n"), "DPI default");
            unit.commands.clear();
            org.json.JSONArray sources = new org.json.JSONArray(Files.readString(Path.of("assets/sources.json")));
            BuildSource fork = BuildSource.download("JayJay3071/nbt-android-auto",sources);
            expect(fork.name.equals("JayJay's fork") && BuildSource.download("a/b",sources).name.equals("a/b"),
                    "preset and custom names");
            engine.install(release, CompanionApi.Slot.B, false, "a",fork);
            expect(new Slots(engine).b.source.repo.equals(fork.repo),"recorded download source");
            expect(unit.commands.stream().noneMatch(c -> c.startsWith("cat > ") && c.contains("/native_service.tmp")),
                    "matching cksum and size skip file rewrite");
            expect(unit.commands.stream().noneMatch(c -> c.contains("/plugin.new")), "matching loader pair kept");
            fails(() -> engine.install(release, CompanionApi.Slot.A, true), "running slot");
            expect(unit.exists(RT_DIR + "/slot-a/running-program"), "running slot protected");
            Files.writeString(unit.path(Installer.SLOT_INFO),"running=b\n");
            engine.install(release, CompanionApi.Slot.A, true);
            expect(unit.text(RT_DIR + "/slot").equals("a\n"), "explicit slot selected");
            expect(!unit.exists(RT_DIR + "/slot-a/running-program"), "explicit slot cleanup");
            engine.uninstall();
            expect(!unit.exists(path),"uninstall removed source");
            expect(!unit.exists(PLUGIN_DIR) && !unit.exists(RT_DIR) && !unit.exists(Installer.SLOT_INFO),
                    "uninstall removed both package folders and loader state");
            expect(unit.exists("/opt/mm/bin/NmeCmdLine"), "outside files preserved");
        }
        System.out.println("Installer checks passed (A/B choice, atomic writes, loader pair, skip unchanged, uninstall)");
    }

    private void writeFailures() throws Exception {
        try (ReleaseZip release = open("release.zip")) {
            Unit interrupted = unit("interrupted");
            fails(() -> new Installer(interrupted, operation(), false).install(release, CompanionApi.Slot.B, false, "b"),
                    "Running slot changed");
            expect(!interrupted.exists(SLOT_B + "/unproven"), "stale confirmation stopped before mark");
            interrupted.interruptWrite = true;
            fails(() -> new Installer(interrupted, operation(), false).install(release, CompanionApi.Slot.AUTO, false),
                    "Interrupted fixture write");
            expect(interrupted.exists(SLOT_B + "/unproven") && interrupted.exists(TARGET + ".tmp"),
                    "interrupted write left mark and temp file");
            expect(!interrupted.exists(TARGET) && interrupted.text(RT_DIR + "/slot").equals("a\n"),
                    "interrupted write did not activate slot");
            new Installer(interrupted, operation(), false).install(release, CompanionApi.Slot.AUTO, false);
            expect(!interrupted.exists(SLOT_B + "/unproven") && interrupted.text(RT_DIR + "/slot").equals("b\n"),
                    "retry completed the slot");

            Unit corrupt = unit("corrupt");
            corrupt.corruptWrite = true;
            fails(() -> new Installer(corrupt, operation(), false).install(release, CompanionApi.Slot.AUTO, false),
                    "Read-back mismatch");
            expect(corrupt.exists(SLOT_B + "/unproven") && !corrupt.exists(TARGET + ".tmp") && !corrupt.exists(TARGET),
                    "mismatch cleaned temp and left mark");
            expect(corrupt.text(RT_DIR + "/slot").equals("a\n"), "mismatch did not activate slot");

            Unit cancelled = unit("cancelled");
            Operation[] token = new Operation[1];
            token[0] = new Operation(message -> {
                if (message.startsWith("  write native_service")) token[0].cancel();
            });
            fails(() -> new Installer(cancelled, token[0], false).install(release, CompanionApi.Slot.AUTO, false),
                    "Cancelled");
            expect(cancelled.exists(SLOT_B + "/unproven") && !cancelled.exists(TARGET),
                    "cancellation left the mark and stopped the write");
        }
        System.out.println("Interrupted write, cancellation, retry and read-back mismatch checks passed");
    }

    private void logsAndReboot() throws Exception {
        Unit unit = unit("logs");
        List<String> progress = new ArrayList<>();
        Operation op = new Operation(progress::add);
        Path logs = root.resolve("logs.zip");
        Installer engine = new Installer(unit, op, false);
        try (ReleaseZip release = open("release.zip")) {
            engine.install(release, CompanionApi.Slot.B, false);
            LogDownload.save(engine, logs, op);
            try (ZipFile zip = new ZipFile(logs.toFile())) {
                String overview = new String(zip.getInputStream(zip.getEntry("overview.txt")).readAllBytes(),
                        StandardCharsets.UTF_8);
                expect(overview.startsWith("installed, not running yet: " + release.version), "pending version in logs");
                expect(zip.getEntry("slog.txt") != null && zip.getEntry("fs/ram3/nbt-aa-boot.log") != null, "log sources");
            }
        }
        unit.resetCode = 127;
        expect(!engine.reboot() && progress.get(progress.size() - 1).contains("power button"), "missing reboot helper");
        unit.resetCode = 0;
        expect(engine.reboot(), "SSH reboot helper used");
        int before = unit.commands.size();
        expect(!new Installer(unit, op, true).reboot() && unit.commands.size() == before, "dry run does not reboot");
        System.out.println("Diagnostic ZIP and SSH reboot checks passed");
    }

    private void dryRun() throws Exception {
        Unit unit = unit("java-unit");
        Files.copy(root.resolve("golden/slot/native_service"), unit.path(TARGET));
        List<String> trace = new ArrayList<>();
        unit.trace = trace;
        Consumer<String> log = message -> { if (message.startsWith("  dry run, ")) trace.add(message); };
        try (ReleaseZip release = open("golden.zip")) {
            new Installer(unit, new Operation(log), true).install(release, CompanionApi.Slot.AUTO, false);
        }
        expect(unit.commands.stream().allMatch(CommandGuard::readsOnly), "dry run issues only reads");
        expect(unit.text(RT_DIR + "/slot").equals("a\n") && !unit.exists(SLOT_B + "/version"), "dry run left files alone");
        // Python has no Companion metadata. Check that single extra write separately.
        String extra = "  dry run, not written: " + SLOT_B + "/source (";
        int index = -1;
        for (int i=0; i<trace.size(); i++) if (trace.get(i).startsWith(extra)) index=i;
        expect(index>=0 && trace.get(index+1).contains(SLOT_B + "/version ("),"source before version");
        trace.remove(index);
        Files.write(root.resolve("java.trace"), trace, StandardCharsets.UTF_8);
    }

    private void guard() throws Exception {
        for (String command : List.of("rm -rf '" + SLOT_B + "/..'", "rm -rf '" + SLOT_B + "/.'",
                "rm -rf /opt", "cd /tmp && rm -f x", "rm -f '" + SLOT_B + "/'*.log", "rm -rf $R",
                "slay -f -Q -s TERM natp native_service", "echo x > /etc/passwd", "dd if=/dev/zero of=/dev/hd0",
                "(cd '" + RT_DIR + "') && rm -f x", "cd '" + RT_DIR + "' || rm -f x",
                "rm -f '" + RT_DIR + "/x' '&&' cat /opt", "test -e \"$(uname)\"", "echo x >| /etc/passwd",
                "true\nrm -rf /opt", "chmod --reference=/etc/passwd 644 '" + RT_DIR + "/file'")) {
            expect(CommandGuard.refused(command) != null, "guard refused " + command);
        }
        expect(CommandGuard.refused("cd '" + RT_DIR + "' && rm -f 'boot.sh' 'VERSION'") == null, "guard allows cleanup");
        expect(CommandGuard.refused("cat '" + RT_DIR + "/logs/a$(b)`c`'") == null, "guard distinguishes literal syntax");
        expect(CommandGuard.refused("cat " + CommandGuard.quote(RT_DIR + "/logs/quo'te")) == null, "safe quoting");
        System.out.println("Command guard refusal checks passed");
    }

    private void usb() throws Exception {
        try (UsbLink link = new UsbLink(0)) {
            try (Socket invalid = dial(link)) {
                invalid.setSoTimeout(1000);
                invalid.getOutputStream().write(Installer.ascii("BADLINK version\n"));
                expect(invalid.getInputStream().read() == -1, "invalid greeting closed");
            }
            try (Socket bad = dial(link); Socket standby = dial(link)) {
                bad.getOutputStream().write(Installer.ascii("USBLINK1 old\n"));
                standby.getOutputStream().write(Installer.ascii("KERNLINK1 kern-helper\n")); // Refined/Kern helper
                bad.setSoTimeout(3000);
                standby.setSoTimeout(3000);
                FutureTask<Void> fake = start(() -> {
                    expect(Arrays.equals(bad.getInputStream().readNBytes(4), Installer.ascii("SSH\n")), "first claim");
                    bad.getOutputStream().write(Installer.ascii("NO\n"));
                    expect(Arrays.equals(standby.getInputStream().readNBytes(4), Installer.ascii("SSH\n")), "retry claim");
                    standby.getOutputStream().write(new byte[]{'O', 'K', '\n', 0, (byte) 255, 42});
                    expect(standby.getInputStream().read() == 99, "raw bytes sent to fake head unit");
                    return null;
                });
                try (Socket raw = link.claim(3000, operation())) {
                    raw.setSoTimeout(1000);
                    expect(Arrays.equals(raw.getInputStream().readNBytes(3), new byte[]{0, (byte) 255, 42}),
                            "raw SSH bytes preserved after OK");
                    raw.getOutputStream().write(99);
                    fake.get(4, TimeUnit.SECONDS);
                }
            }
            expect(link.state() == CompanionApi.UsbState.RECONNECTING, "reconnect state after last claim");
            try (Socket lost = dial(link)) {
                lost.getOutputStream().write(Installer.ascii("USBLINK1 lost\n"));
                long end = System.nanoTime() + TimeUnit.SECONDS.toNanos(2);
                while (link.state() != CompanionApi.UsbState.READY && System.nanoTime() < end) Thread.sleep(10);
                expect(link.state() == CompanionApi.UsbState.READY, "standby became ready");
            }
            long end = System.nanoTime() + TimeUnit.SECONDS.toNanos(4);
            while (link.state() == CompanionApi.UsbState.READY && System.nanoTime() < end) Thread.sleep(10);
            expect(link.state() == CompanionApi.UsbState.RECONNECTING, "dead standby reaped");
            try {
                link.claim(50, operation());
                throw new AssertionError("claim should time out");
            } catch (SocketTimeoutException expected) {
                // The caller can try the network.
            }
            Operation cancelled = operation();
            FutureTask<Void> waiting = start(() -> {
                try {
                    link.claim(5000, cancelled);
                    throw new AssertionError("claim should cancel");
                } catch (InterruptedIOException e) {
                    expect(e.getMessage().contains("Cancelled"), "cancelled claim");
                }
                return null;
            });
            cancelled.cancel();
            waiting.get(1, TimeUnit.SECONDS);
        }
        System.out.println("USB loopback checks passed (greeting, KERNLINK1, standby, reconnect, raw stream, timeout, cancel)");
    }

    private void keys() throws Exception {
        byte[] first = AdbRepairKey.generate();
        byte[] second = AdbRepairKey.generate();
        expect(!Arrays.equals(first, second), "per-repair key is unique");
        String[] lines = new String(first, StandardCharsets.US_ASCII).split("\n");
        expect(lines.length == 4 && lines[0].equals("USBLINK-KEY 1") && lines[1].matches("n [0-9a-f]{512}") &&
                lines[2].matches("d [0-9a-f]{512}"), "helper key format");
        byte[] encoded = Base64.getDecoder().decode(lines[3].split(" ")[1]);
        ByteBuffer blob = ByteBuffer.wrap(encoded).order(ByteOrder.LITTLE_ENDIAN);
        expect(encoded.length == 524 && blob.getInt() == 64 && blob.getInt(520) == 65537, "ADB public key format");
        Arrays.fill(first, (byte) 0);
        Arrays.fill(second, (byte) 0);

        Map<String, String> stored = new HashMap<>();
        CompanionApi.PinStore pins = new CompanionApi.PinStore() {
            @Override public String load(String endpoint) { return stored.get(endpoint); }
            @Override public String pinIfAbsent(String endpoint, String fingerprint) {
                stored.putIfAbsent(endpoint, fingerprint);
                return stored.get(endpoint);
            }
        };
        SshExec.PinRepository accepted = new SshExec.PinRepository("head-unit", 22, pins,
                (host, port, fingerprint) -> fingerprint.startsWith("SHA256:"), operation());
        expect(accepted.check("ignored", new byte[]{4}) == 0, "first trust can save the pin");
        SshExec.PinRepository existing = new SshExec.PinRepository("head-unit", 22, pins,
                (host, port, fingerprint) -> { throw new AssertionError("pin already exists"); }, operation());
        expect(existing.check("ignored", new byte[]{4}) == 0, "existing pin accepted");
        expect(existing.check("ignored", new byte[]{5}) == 2, "changed pin refused");
        System.out.println("Per-repair ADB key format and SSH pin checks passed");
    }

    private void localRelease(Path zip) throws Exception {
        String name = zip.getFileName().toString();
        byte[] archive = Files.readAllBytes(zip);
        byte[] checksum = Installer.ascii(ReleaseZip.hex(ReleaseZip.sha256().digest(archive)) + "  " + name + "\n");
        try (ReleaseZip release = ReleaseZip.inspect(root, new java.io.ByteArrayInputStream(archive), name,
                new java.io.ByteArrayInputStream(checksum), operation())) {
            System.out.println("Local release format smoke test passed (" + release.files.size() + " entries, local checksum)");
        }
    }

    private static <T> FutureTask<T> start(java.util.concurrent.Callable<T> action) {
        FutureTask<T> task = new FutureTask<>(action);
        Thread thread = new Thread(task);
        thread.setDaemon(true);
        thread.start();
        return task;
    }

    private static Socket dial(UsbLink link) throws IOException {
        return new Socket(InetAddress.getByAddress(new byte[]{127, 0, 0, 1}), link.port());
    }

    private Unit unit(String name) throws Exception {
        Path dir = root.resolve(name);
        Process process = new ProcessBuilder(python, "-B", "tests/fixture.py", "unit", dir.toString()).inheritIO().start();
        expect(process.waitFor() == 0, "fixture setup");
        return new Unit(dir);
    }

    @FunctionalInterface
    private interface Checked { void run() throws Exception; }

    private static void fails(Checked action, String wanted) throws Exception {
        try {
            action.run();
        } catch (IOException expected) {
            expect(expected.getMessage().contains(wanted), "expected " + wanted + ", received " + expected.getMessage());
            return;
        }
        throw new AssertionError("Expected failure: " + wanted);
    }

    private static void expect(boolean value, String label) {
        if (!value) throw new AssertionError(label);
    }

    private final class Unit implements Exec {
        final Path dir;
        final List<String> commands = new ArrayList<>();
        List<String> trace;
        boolean interruptWrite;
        boolean corruptWrite;
        int resetCode = 127;

        Unit(Path dir) { this.dir = dir; }
        Path path(String absolute) { return dir.resolve(absolute.substring(1)); }
        boolean exists(String absolute) { return Files.exists(path(absolute)); }
        String text(String absolute) throws IOException { return Files.readString(path(absolute)); }

        @Override
        public Result execute(String command, byte[] stdin, int timeout, Operation op) throws IOException {
            commands.add(command);
            if (trace != null) trace.add("sent: " + command);
            if (command.startsWith("R=")) {
                expect(command.contains("LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib $S/nbt_reset"), "fixed reboot command");
                return new Result(resetCode, Exec.EMPTY, Exec.EMPTY);
            }
            if (command.equals("cat > " + CommandGuard.quote(TARGET + ".tmp"))) {
                if (interruptWrite) {
                    Files.write(path(TARGET + ".tmp"), new byte[]{stdin[0]});
                    interruptWrite = false;
                    throw new IOException("Interrupted fixture write");
                }
                if (corruptWrite) {
                    stdin = stdin.clone();
                    stdin[0] ^= 1;
                }
            }
            Process proc = new ProcessBuilder(python, "-B", "tests/fixture.py", "exec", dir.toString(), command).start();
            try (OutputStream input = proc.getOutputStream()) { input.write(stdin); }
            byte[] out = proc.getInputStream().readAllBytes();
            byte[] err = proc.getErrorStream().readAllBytes();
            try {
                return new Result(proc.waitFor(), out, err);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new InterruptedIOException();
            } finally {
                proc.destroy();
            }
        }

        @Override public void close() {}
    }
}
