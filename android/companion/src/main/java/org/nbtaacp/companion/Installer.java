package org.nbtaacp.companion;

import java.io.IOException;
import java.io.InterruptedIOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;

import static org.nbtaacp.companion.CommandGuard.quote;

final class Installer {
    static final String RT_DIR = "/var/opt/hmi/data/rw/NbtAndroidAutoRT";
    static final String PLUGIN_DIR = "/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto";
    static final String SLOT_FILE = RT_DIR + "/slot";
    static final String SLOT_INFO = "/fs/ram3/nbt-aa-slot-info";
    static final String SLOT_LINK = "/fs/ram3/nbt-aa-slot";
    static final String NATIVE_DIR = "/fs/ram3/nbt-aa-native";
    static final String MANUAL_RESTART = "Hold the power button for about 30 s.";
    static final String REBOOT_COMMAND = "R=" + quote(RT_DIR) + "; S=" + quote(SLOT_LINK) +
            "; test -x $S/nbt_reset || S=$R/slot-`sed 1q $R/slot 2>/dev/null`; " +
            "test -x $S/nbt_reset || S=$R; test -x $S/nbt_reset || exit 127; " +
            "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib $S/nbt_reset";
    private static final long[] CRC_TABLE = crcTable();

    private final Exec exec;
    private final Operation op;
    private final boolean dryRun;

    Installer(Exec exec, Operation op, boolean dryRun) {
        this.exec = exec;
        this.op = op;
        this.dryRun = dryRun;
    }

    Exec.Result run(String command) throws IOException { return run(command, true); }

    Exec.Result run(String command, boolean check) throws IOException {
        return run(command, Exec.EMPTY, check);
    }

    private Exec.Result run(String command, byte[] input, boolean check) throws IOException {
        op.check();
        String problem = CommandGuard.refused(command);
        if (problem != null) {
            throw new InstallException("Refused, nothing of it sent to the head unit (" + problem + "): " + command);
        }
        if (dryRun && !CommandGuard.readsOnly(command)) {
            op.log("  dry run, not sent: " + command);
            return new Exec.Result(0, Exec.EMPTY, Exec.EMPTY);
        }
        Exec.Result result = exec.execute(command, input, 120, op);
        if (result.code == -1) throw new InstallException("SSH connection lost.");
        op.check();
        if (check && result.code != 0) {
            throw new InstallException("Command failed (" + result.code + "): " + command + "\n" + result.error());
        }
        return result;
    }

    void put(byte[] data, String target, String mode) throws IOException {
        op.check();
        String tmp = quote(target + ".tmp");
        String write = "cat > " + tmp;
        if (dryRun) {
            String problem = CommandGuard.refused(write);
            if (problem != null) throw new InstallException("Refused (" + problem + "): " + target);
            op.log("  dry run, not written: " + target + " (" + data.length + " bytes)");
            return;
        }
        run(write, data, true);
        byte[] back = run("cat " + tmp).out;
        if (!Arrays.equals(data, back)) {
            run("rm -f " + tmp, false);
            throw new InstallException("Read-back mismatch: " + target + " (" + back.length +
                    " of " + data.length + " bytes back)");
        }
        run("chmod " + mode + " " + tmp + " && mv " + tmp + " " + quote(target));
    }

    void install(ReleaseZip release, CompanionApi.Slot slot, boolean force) throws IOException {
        install(release, slot, force, null);
    }

    void install(ReleaseZip release, CompanionApi.Slot slot, boolean force, String reviewedRunning) throws IOException {
        install(release,slot,force,reviewedRunning,release.source);
    }

    void install(ReleaseZip release, CompanionApi.Slot slot, boolean force, String reviewedRunning,
                 BuildSource source) throws IOException {
        if (dryRun) op.log("DRY RUN: only commands that read are sent; everything else is printed");
        op.log("Package " + release.version + ", " + release.files.size() + " files");
        preflight();
        run("chmod 700 " + quote(RT_DIR));
        String running = "";
        for (String line : run("cat " + quote(SLOT_INFO), false).text().split("\\R")) {
            if (line.startsWith("running=a") || line.startsWith("running=b")) running = line.substring(8, 9);
        }
        String selected = selectedSlot(run("cat " + quote(SLOT_FILE), false).text());
        if (reviewedRunning != null && !running.equals(reviewedRunning)) {
            throw new InstallException("Running slot changed. Review both slots again.");
        }
        String target = slot == CompanionApi.Slot.AUTO
                ? Slots.target(running, selected)
                : slot.name().toLowerCase(Locale.ROOT);
        if (target.equals(running)) throw new InstallException("Cannot overwrite the running slot.");
        String upper = target.toUpperCase(Locale.ROOT);
        op.log("Installing into slot " + upper + " (running now: " +
                (running.isEmpty() ? "none" : running.toUpperCase(Locale.ROOT)) + ")");
        String slotDir = RT_DIR + "/slot-" + target;
        List<WriteEntry> plugin = new ArrayList<>();
        List<WriteEntry> rest = new ArrayList<>();
        Set<String> directories = new TreeSet<>();
        Set<String> slotNames = new TreeSet<>();
        for (ReleaseZip.FileEntry file : release.files) {
            String path = file.target.replace("{slot}", slotDir);
            WriteEntry entry = new WriteEntry(file, path);
            if (path.startsWith(PLUGIN_DIR + "/")) {
                plugin.add(entry);
            } else {
                rest.add(entry);
                directories.add(path.substring(0, path.lastIndexOf('/')));
                if (path.startsWith(slotDir + "/")) slotNames.add(entry.name);
            }
        }

        op.log("mark");
        run("mkdir -p " + quote(slotDir) + " && touch " + quote(slotDir + "/unproven") + " && rm -f " +
                quote(slotDir + "/proven"));
        for (String dir : directories) run("mkdir -p " + quote(dir));
        int skipped = writeFiles(release, rest, force);
        op.log("  " + skipped + " of " + rest.size() + " files unchanged, not written again");
        Set<String> keep = new HashSet<>(slotNames);
        keep.add("unproven");
        keep.add("version");
        keep.add("source");
        for (String name : listing(slotDir)) {
            if (!keep.contains(name)) {
                op.log("  remove " + name + " (not in this package)");
                run("rm -rf " + quote(slotDir + "/" + name), false);
            }
        }
        put(source.encode(release.version), slotDir + "/source", "644");
        put(ascii(release.version + "\n"), slotDir + "/version", "644");
        op.commit();
        run("rm -f " + quote(slotDir + "/unproven"));
        put(ascii(target + "\n"), SLOT_FILE, "644");
        op.log("Slot " + upper + " is complete and is used from the next start on.");

        op.log("loader");
        installPluginFolder(release, plugin, force);
        op.log("finish");
        slotNames.add("VERSION");
        List<String> moved = new ArrayList<>();
        for (String name : slotNames) moved.add(quote(name));
        run("cd " + quote(RT_DIR) + " && rm -f " + String.join(" ", moved), false);
        run("rm -f " + quote(SLOT_LINK + "/unproven"), false);
        String dpi = quote(RT_DIR + "/vid.dpi");
        run("test -f " + dpi + " || echo 100 > " + dpi);
        run("rm -f " + quote(RT_DIR + "/disabled"));
        run("rm -f " + quote(RT_DIR + "/gateway"), false);
        op.log(run("ls -l " + quote(RT_DIR) + " " + quote(slotDir) + " " + quote(PLUGIN_DIR), false).text().stripTrailing());
        op.log("Done. Now restart iDrive (the \"Reboot head unit\" button, or hold the power button for about " +
                "30 s). Then: hold BACK to open CarPlay / Android Auto.");
    }

    private void preflight() throws IOException {
        String info = String.join(" ", words(run("uname -s; uname -m; uname -r", false).text()));
        op.log("System: " + info);
        if (!info.equals("QNX") && !info.startsWith("QNX ")) {
            throw new InstallException("This is not a QNX head unit (uname: " + info + ").");
        }
        check("test -d '/var/opt/hmi/data/rw'", "HMI data directory /var/opt/hmi/data/rw", true);
        check("test -x '/opt/mm/bin/NmeCmdLine'", "Cinemo NmeCmdLine (video decoder)", true);
        check("test -f '/opt/mm/lib/cinemo/cinemo_classes.xml'", "Cinemo configuration", true);
        check("test -f '/opt/sys/lib/libsys_dsi_colibry.so.3'", "DSI library (iDrive controller)", false);
        check("test -e '/dev/DisplayManager:0'", "DisplayManager", false);
        if (run("test -d /opt/hmi/ID5/data/ro/Plugins/NbtAad -o -d /var/opt/hmi/data/rw/Plugins/NbtAad",
                false).code == 0) {
            op.log("  warning another Android Auto solution (NbtAad) is installed - do not run both at once");
        }
        String probe = quote(RT_DIR + "/.write-test");
        run("mkdir -p " + quote(RT_DIR) + " " + quote(PLUGIN_DIR));
        if (run("touch " + probe + " && rm -f " + probe, false).code != 0) {
            throw new InstallException("The HMI data directory is read-only.");
        }
    }

    private void check(String command, String what, boolean required) throws IOException {
        boolean ok = run(command, false).code == 0;
        op.log((ok ? "  ok      " : required ? "  MISSING " : "  warning ") + what);
        if (!ok && required) {
            throw new InstallException("Unsupported head unit: " + what + " not found. Only the original NBT is supported.");
        }
    }

    private int writeFiles(ReleaseZip release, List<WriteEntry> entries, boolean force) throws IOException {
        Map<String, String> sums = force ? Map.of() : installedSums(entries);
        int skipped = 0;
        for (WriteEntry entry : entries) {
            byte[] data = release.content(entry.file, op);
            if (same(sums, entry, data)) {
                run("chmod " + entry.file.mode + " " + quote(entry.path));
                op.log(format("  same  %-46s %8d bytes", entry.name, data.length));
                skipped++;
            } else {
                op.log(format("  write %-46s %8d bytes", entry.name, data.length));
                put(data, entry.path, entry.file.mode);
            }
            op.log("verified " + data.length);
        }
        return skipped;
    }

    private void installPluginFolder(ReleaseZip release, List<WriteEntry> entries, boolean force) throws IOException {
        List<String> names = new ArrayList<>();
        for (WriteEntry entry : entries) names.add(entry.name);
        names.sort(null);
        List<String> present = listing(PLUGIN_DIR);
        present.sort(null);
        Map<String, String> sums = force ? Map.of() : installedSums(entries);
        boolean unchanged = !force && present.equals(names);
        if (unchanged) {
            for (WriteEntry entry : entries) {
                if (!same(sums, entry, release.content(entry.file, op))) {
                    unchanged = false;
                    break;
                }
            }
        }
        if (unchanged) {
            for (WriteEntry entry : entries) {
                op.log(format("  same  %-46s", entry.name));
                op.log("verified " + entry.file.zipEntry.getSize());
            }
            return;
        }

        String folder = quote(PLUGIN_DIR);
        String staging = quote(RT_DIR + "/plugin.new");
        String old = quote(RT_DIR + "/plugin.old");
        run("rm -rf " + staging + " " + old + " && mkdir -p " + staging);
        for (WriteEntry entry : entries) {
            byte[] data = release.content(entry.file, op);
            op.log(format("  write %-46s %8d bytes", entry.name, data.length));
            put(data, RT_DIR + "/plugin.new/" + entry.name, entry.file.mode);
            op.log("verified " + data.length);
        }
        run("(test ! -d " + folder + " || mv " + folder + " " + old + ") && mv " + staging + " " + folder +
                " && rm -rf " + old);
        op.log("  " + PLUGIN_DIR + ": the loader and the manifest swapped in");
    }

    void uninstall() throws IOException {
        if (dryRun) op.log("DRY RUN: only commands that read are sent; everything else is printed");
        if (run("test -d '/var/opt/hmi/data/rw'", false).code != 0) {
            throw new InstallException("HMI data directory not found.");
        }
        run("test -d " + quote(RT_DIR) + " && touch " + quote(RT_DIR + "/disabled"), false);
        op.log("  stopping the Android Auto service");
        run("slay -f -Q -s TERM native_service", false);
        run("slay -f -Q -s TERM nbt_cluster", false);
        run("slay -f -Q -s TERM nbt_remote", false);
        for (int i = 0; i < 30; i++) {
            try {
                op.check();
                Thread.sleep(100);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new InterruptedIOException("Cancelled.");
            }
        }
        run("rm -f " + quote(SLOT_LINK) + " " + quote(SLOT_INFO), false);
        for (String dir : List.of(PLUGIN_DIR, RT_DIR)) {
            run("rm -r " + quote(dir), false);
            boolean still = run("test -e " + quote(dir), false).code == 0;
            op.log("  " + (still ? "NOT removed " : "removed ") + dir);
            if (still) throw new InstallException("Could not remove " + dir);
        }
        op.log("Removed. Everything is gone after the next iDrive restart.");
    }

    boolean reboot() throws IOException {
        if (dryRun) {
            op.log("  dry run, no reboot");
            return false;
        }
        op.check();
        op.log("Rebooting the head unit (nbt_reset) ...");
        if (CommandGuard.refused(REBOOT_COMMAND) != null) throw new InstallException("Reboot refused.");
        Exec.Result result = exec.execute(REBOOT_COMMAND, Exec.EMPTY, 30, op);
        op.check();
        if (result.code == 127) {
            op.log("nbt_reset is not installed on the head unit yet. " + MANUAL_RESTART);
            return false;
        }
        if (result.code != 0 && result.code != -1) {
            throw new InstallException("nbt_reset failed (" + result.code + "): " + result.text() +
                    new String(result.err, StandardCharsets.UTF_8));
        }
        op.log("The head unit is rebooting.");
        return true;
    }

    List<String> listing(String folder) throws IOException {
        List<String> names = new ArrayList<>();
        for (String name : words(run("ls " + quote(folder), false).text())) {
            if (!name.equals(".") && !name.equals("..") && !name.contains("/") &&
                    name.chars().noneMatch(Character::isISOControl)) names.add(name);
        }
        return names;
    }

    private Map<String, String> installedSums(List<WriteEntry> targets) throws IOException {
        List<String> paths = new ArrayList<>();
        for (WriteEntry target : targets) paths.add(quote(target.path));
        Map<String, String> sums = new HashMap<>();
        for (String line : run("cksum " + String.join(" ", paths) + " 2>/dev/null", false).text().split("\\R")) {
            String[] parts = line.strip().split("\\s+", 3);
            if (parts.length == 3 && parts[0].matches("[0-9]+") && parts[1].matches("[0-9]+")) {
                sums.put(parts[2], parts[0] + " " + parts[1]);
            }
        }
        return sums;
    }

    private static boolean same(Map<String, String> sums, WriteEntry entry, byte[] data) {
        String sum = sums.get(entry.path);
        return sum != null && sum.equals(posixCksum(data) + " " + data.length);
    }

    static long posixCksum(byte[] data) {
        long crc = 0;
        for (byte value : data) crc = ((crc << 8) & 0xffffffffL) ^ CRC_TABLE[((int) (crc >>> 24) ^ value) & 255];
        for (int n = data.length; n != 0; n >>>= 8) {
            crc = ((crc << 8) & 0xffffffffL) ^ CRC_TABLE[((int) (crc >>> 24) ^ n) & 255];
        }
        return (~crc) & 0xffffffffL;
    }

    private static long[] crcTable() {
        long[] table = new long[256];
        for (int i = 0; i < table.length; i++) {
            long crc = (long) i << 24;
            for (int b = 0; b < 8; b++) {
                crc = (crc << 1) ^ ((crc & 0x80000000L) != 0 ? 0x04c11db7L : 0);
            }
            table[i] = crc & 0xffffffffL;
        }
        return table;
    }

    static String selectedSlot(String text) { return text.strip().toLowerCase(Locale.ROOT).startsWith("b") ? "b" : "a"; }
    static byte[] ascii(String text) { return text.getBytes(StandardCharsets.US_ASCII); }
    static String[] words(String text) { return text.isBlank() ? new String[0] : text.strip().split("\\s+"); }
    static String format(String format, Object... args) { return String.format(Locale.ROOT, format, args); }

    private static final class WriteEntry {
        final ReleaseZip.FileEntry file;
        final String path;
        final String name;

        WriteEntry(ReleaseZip.FileEntry file, String path) {
            this.file = file;
            this.path = path;
            this.name = path.substring(path.lastIndexOf('/') + 1);
        }
    }
}
