package org.nbtaacp.companion;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Map;
import javax.net.SocketFactory;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.Locale;
import java.util.Objects;
import java.util.function.Consumer;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** Blocking backend. A UI calls one operation at a time on a worker and may cancel from another thread. */
public final class CompanionApi implements AutoCloseable {
    public static final String DEFAULT_HOST = "169.254.199.99";
    public static final int DEFAULT_PORT = 22;
    public static final String USB_APPROVAL = "Enable USB debugging, plug in and start Android Auto. " +
            "When the phone asks \"Allow USB debugging?\", approve your head unit.";
    public static final String MANUAL_RESTART = Installer.MANUAL_RESTART;

    public enum Slot { AUTO, A, B }
    public enum Transport { USB, NETWORK }
    public enum UsbState { OFF, LISTENING, READY, RECONNECTING, PORT_BUSY }
    public enum RebootResult { REQUESTED, MANUAL_RESTART, DRY_RUN }

    /** Returns the pin already saved for this endpoint, or the new pin if this call saved it. */
    public interface PinStore {
        String load(String endpoint) throws IOException;
        String pinIfAbsent(String endpoint, String fingerprint) throws IOException;
    }

    /** Called on the worker before the password is sent. The application may pin on first use. */
    @FunctionalInterface
    public interface TrustPrompt {
        boolean accept(String host, int port, String fingerprint) throws IOException;
    }

    public static final class Inspection {
        public final String version;
        public final int fileCount;
        public final long bytes;

        Inspection(ReleaseZip release) {
            version = release.version;
            fileCount = release.files.size();
            bytes = release.files.stream().mapToLong(f -> f.zipEntry.getSize()).sum();
        }
    }

    private static final String USB_KEY = Installer.RT_DIR + "/usblink.key";
    private static final String USB_ON = Installer.RT_DIR + "/usblink-on";
    private static final String USB_OFF = Installer.RT_DIR + "/usblink-off";


    private final Path cache;
    private final PinStore pins;
    private UsbLink usb;
    private Operation active;
    private boolean closed;
    private ReleaseZip release;
    private SshExec ssh;
    private Transport transport;

    /** Uses a private cache directory. The listener starts immediately, without inspecting a ZIP or connecting. */
    public CompanionApi(Path cache, PinStore pins) throws IOException {
        this.cache = Files.createDirectories(cache);
        this.pins = Objects.requireNonNull(pins);
        listener();
    }

    // Another app may own the loopback port at launch. Retry the bind on each connection attempt.
    private synchronized UsbLink listener() {
        if (!closed && usb == null) {
            try {
                usb = new UsbLink(UsbLink.PORT);
            } catch (IOException busy) {
                return null;
            }
        }
        return usb;
    }

    public synchronized UsbState usbState() {
        if (closed) return UsbState.OFF;
        return usb == null ? UsbState.PORT_BUSY : usb.state();
    }

    /** Takes ownership of the input streams. Optionally select SHA256SUMS.txt beside the original ZIP. */
    public Inspection inspectZip(InputStream zip, String filename, InputStream sums, Consumer<String> progress)
            throws IOException {
        try (InputStream archive = zip; InputStream checksums = sums) {
            return perform(progress, op -> {
                ReleaseZip previous = release;
                release = null;
                if (previous != null) previous.close();
                op.attach(() -> {
                    UsbLink.closeQuietly(archive);
                    UsbLink.closeQuietly(checksums);
                });
                try {
                    release = ReleaseZip.inspect(cache, archive, filename, checksums, op);
                    op.check();
                    Inspection result = new Inspection(release);
                    op.log("Package " + result.version + " (" + result.fileCount + " files)");
                    return result;
                } catch (IOException | RuntimeException e) {
                    UsbLink.closeQuietly(release);
                    release = null;
                    op.check();
                    throw e;
                } finally {
                    op.detach();
                }
            });
        }
    }

    /** Starts a session with a copy of the password. Wipe the caller's array once no longer needed. */
    public Transport connect(String host, int port, char[] password, TrustPrompt trust, Consumer<String> progress)
            throws IOException {
        return connect(host, port, password, trust, false, javax.net.SocketFactory.getDefault(), progress);
    }

    /** Allows an explicit network route, such as an Android Ethernet Network's socket factory. */
    public Transport connect(String host, int port, char[] password, TrustPrompt trust, boolean networkOnly,
            javax.net.SocketFactory network, Consumer<String> progress) throws IOException {
        return connect(host, port, password, trust, networkOnly, Map.of("Network", network), progress);
    }

    String route;

    Transport connect(String host, int port, char[] password, TrustPrompt trust, boolean networkOnly,
                      Map<String, SocketFactory> routes, Consumer<String> progress) throws IOException {
        String endpoint = (host == null || host.isBlank() ? DEFAULT_HOST : host.strip()).toLowerCase(Locale.ROOT);
        if (!endpoint.matches("[A-Za-z0-9_.:%-]{1,253}") || port < 1 || port > 65535) {
            throw new InstallException("Enter a valid head unit host and port.");
        }
        Objects.requireNonNull(routes);
        Objects.requireNonNull(trust);
        char[] copy = Objects.requireNonNull(password).clone();
        try {
            return perform(progress, op -> {
                closeSession();
                ConnectionRace winner = new ConnectionRace(networkOnly ? null : listener(), endpoint, port, copy,
                        pins, trust, routes, op);
                ssh = winner.session;
                route = winner.route;
                transport = route.equals("USB") ? Transport.USB : Transport.NETWORK;
                return transport;
            });
        } finally {
            Arrays.fill(copy, '\0');
        }
    }

    public Slots slots() throws IOException {
        return perform(null, op -> new Slots(installer(op, false)));
    }

    public void select(Slot slot) throws IOException {
        perform(null, op -> {
            Installer engine = installer(op, false);
            Slots state = new Slots(engine);
            Slots.Card card = slot == Slot.A ? state.a : state.b;
            if (slot == Slot.AUTO || card.health == Slots.Health.EMPTY || card.health == Slots.Health.BROKEN)
                throw new InstallException("Slot is unavailable.");
            engine.put(Installer.ascii(slot == Slot.A ? "a\n" : "b\n"), Installer.SLOT_FILE, "644");
            return null;
        });
    }

    public void install(Slot slot, boolean force, boolean dryRun, Consumer<String> progress) throws IOException {
        install(slot, force, dryRun, progress, null, null);
    }

    void install(Slot slot, boolean force, boolean dryRun, Consumer<String> progress, String reviewedRunning, BuildSource source)
            throws IOException {
        perform(progress, op -> {
            if (release == null) throw new InstallException("Select and verify a release ZIP first.");
            installer(op, dryRun).install(release, Objects.requireNonNull(slot), force, reviewedRunning,
                    source == null ? release.source : source);
            return null;
        });
    }

    public void uninstall(boolean dryRun, Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            if (!dryRun) requireNetwork("Uninstall stops Android Auto and closes the USB link.");
            installer(op, dryRun).uninstall();
            return null;
        });
    }

    public void fetchLogs(Path target, Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            LogDownload.save(installer(op, false), target, op);
            return null;
        });
    }

    public RebootResult reboot(boolean dryRun, Consumer<String> progress) throws IOException {
        return perform(progress, op -> {
            if (dryRun) {
                op.log("  dry run, no reboot");
                return RebootResult.DRY_RUN;
            }
            if (ssh == null || !ssh.connected()) {
                op.log(MANUAL_RESTART);
                return RebootResult.MANUAL_RESTART;
            }
            return installer(op, false).reboot() ? RebootResult.REQUESTED : RebootResult.MANUAL_RESTART;
        });
    }

    /** Repairs a missing key, or replaces it with explicit consent. Uses a network SSH session. */
    public void setupUsbLink(boolean replaceKey, Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            requireNetwork("USB repair needs a Wi-Fi or Ethernet SSH session.");
            Installer engine = installer(op, false);
            if (engine.run("test -d " + CommandGuard.quote(Installer.RT_DIR), false).code != 0) {
                throw new InstallException("Install the package with the PC installer first.");
            }
            if (replaceKey || engine.run("test -f " + CommandGuard.quote(USB_KEY), false).code != 0) {
                byte[] key = AdbRepairKey.generate();
                try {
                    engine.put(key, USB_KEY, "600");
                } finally {
                    Arrays.fill(key, (byte) 0);
                }
            }
            engine.put(Exec.EMPTY, USB_ON, "600");
            engine.run("rm -f " + CommandGuard.quote(USB_OFF));
            op.log(USB_APPROVAL);
            return null;
        });
    }

    /** Writes a repair ZIP containing a private key. Import the two files locally, then delete the export. */
    public void exportUsbLinkRepair(OutputStream output, Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            byte[] key = AdbRepairKey.generate();
            try (ZipOutputStream zip = new ZipOutputStream(output)) {
                op.check();
                zip.putNextEntry(new ZipEntry("usblink.key"));
                zip.write(key);
                zip.closeEntry();
                zip.putNextEntry(new ZipEntry("usblink-on"));
                zip.closeEntry();
            } finally {
                Arrays.fill(key, (byte) 0);
            }
            op.log("Copy both files to the package directory with the PC connection. Remove usblink-off if present.");
            op.log(USB_APPROVAL);
            return null;
        });
    }

    public void disableUsbLink(boolean removeKey, Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            requireNetwork("Disabling the USB link needs a Wi-Fi or Ethernet SSH session.");
            Installer engine = installer(op, false);
            engine.put(Exec.EMPTY, USB_OFF, "600");
            engine.run("rm -f " + CommandGuard.quote(USB_ON));
            if (removeKey) engine.run("rm -f " + CommandGuard.quote(USB_KEY) + " " + CommandGuard.quote(USB_KEY + ".tmp"));
            return null;
        });
    }

    private Installer installer(Operation op, boolean dryRun) throws InstallException {
        if (ssh == null || !ssh.connected()) throw new InstallException("Connect to the head unit first.");
        return new Installer(ssh, op, dryRun);
    }

    private void requireNetwork(String message) throws InstallException {
        if (transport != Transport.NETWORK) throw new InstallException(message + " Connect over Wi-Fi or Ethernet.");
    }

    public void disconnect(Consumer<String> progress) throws IOException {
        perform(progress, op -> {
            closeSession();
            return null;
        });
    }

    private void closeSession() {
        if (ssh != null) ssh.close();
        ssh = null;
        transport = null;
        route = null;
    }

    public void cancel() {
        Operation operation;
        synchronized (this) { operation = active; }
        if (operation != null) operation.cancel();
    }

    @Override
    public void close() {
        Operation operation;
        synchronized (this) {
            if (closed) return;
            closed = true;
            operation = active;
        }
        UsbLink.closeQuietly(usb);
        if (operation == null) dispose();
        else operation.cancel();
    }

    private void dispose() {
        closeSession();
        UsbLink.closeQuietly(release);
        release = null;
    }

    @FunctionalInterface
    private interface Work<T> { T run(Operation op) throws IOException; }

    private <T> T perform(Consumer<String> progress, Work<T> work) throws IOException {
        Operation op = new Operation(progress == null ? message -> {} : progress);
        synchronized (this) {
            if (closed) throw new InstallException("The companion is closed.");
            if (active != null) throw new InstallException("Another companion operation is in progress.");
            active = op;
        }
        try {
            T result = work.run(op);
            op.check();
            return result;
        } finally {
            synchronized (this) {
                active = null;
                if (closed) dispose();
            }
        }
    }
}
