package org.nbtaacp.companion;

import java.io.IOException;
import org.json.*;
import java.nio.charset.StandardCharsets;
import java.math.BigInteger;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

import static org.nbtaacp.companion.CommandGuard.quote;
import static org.nbtaacp.companion.Installer.NATIVE_DIR;
import static org.nbtaacp.companion.Installer.PLUGIN_DIR;
import static org.nbtaacp.companion.Installer.RT_DIR;
import static org.nbtaacp.companion.Installer.SLOT_FILE;
import static org.nbtaacp.companion.Installer.SLOT_INFO;

final class LogDownload {
    private static final String BOOT_LOG = "/fs/ram3/nbt-aa-boot.log";
    private static final String SLOT_A_VERSION = RT_DIR + "/slot-a/version";
    private static final String SLOT_B_VERSION = RT_DIR + "/slot-b/version";
    private static final Set<String> TRACKED = Set.of(SLOT_INFO, SLOT_FILE, BOOT_LOG, SLOT_A_VERSION, SLOT_B_VERSION);

    static void save(Installer installer, Path target, Operation op) throws IOException {
        save(installer,target,op,null,new JSONArray());
    }

    static void save(Installer installer, Path target, Operation op, byte[] password, JSONArray history) throws IOException {
        List<String> sources = new ArrayList<>();
        for (String directory : List.of(RT_DIR + "/logs", RT_DIR + "/logs.prev", RT_DIR + "/snapshots")) {
            if (installer.run("test -d " + quote(directory), false).code == 0) {
                for (String name : installer.listing(directory)) sources.add(directory + "/" + name);
            }
        }
        sources.addAll(List.of("/fs/ram3/nbt-aa-plugin.log", BOOT_LOG, "/fs/ram3/nbt-aa-state",
                "/fs/ram3/nbt-cluster.log", NATIVE_DIR + "/native.log", NATIVE_DIR + "/wifi.log",
                NATIVE_DIR + "/wifi.log.1", NATIVE_DIR + "/iapgate.log", "/fs/ram3/nbt-keygen.log",
                SLOT_INFO, SLOT_FILE, SLOT_A_VERSION, SLOT_B_VERSION, RT_DIR + "/vid.dpi", "/fs/ram3/nbt-reboot.log"));
        List<String> nativeNames = installer.listing(NATIVE_DIR);
        for (String kind : List.of("carplay", "nbt_decoder", "capture")) {
            for (String name : newestLogs(nativeNames, kind)) sources.add(NATIVE_DIR + "/" + name);
        }
        for (String folder : List.of("/var/dump", "/var/dump/save")) {
            for (String name : installer.listing(folder)) {
                if (name.endsWith(".log")) sources.add(folder + "/" + name);
            }
        }
        List<String> freezes = new ArrayList<>();
        for (String name : installer.listing(RT_DIR)) {
            if (name.startsWith("freeze-")) freezes.add(name);
        }
        freezes.sort(null);
        if (!freezes.isEmpty()) {
            String folder = RT_DIR + "/" + freezes.get(freezes.size() - 1);
            List<String> snapshots = installer.listing(folder);
            snapshots.sort(null);
            if (!snapshots.isEmpty()) {
                Set<String> ends = new TreeSet<>(List.of(snapshots.get(0), snapshots.get(snapshots.size() - 1)));
                for (String snap : ends) {
                    String dir = folder + "/" + snap;
                    for (String name : installer.listing(dir)) sources.add(dir + "/" + name);
                }
            }
        }

        int count = 0;
        String pending;
        Map<String, String> texts = new HashMap<>();
        Set<String> written = new HashSet<>();
        Path temp = Files.createTempFile(target.toAbsolutePath().getParent(), ".logs-", ".part");
        try {
            try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(temp))) {
                for (String path : sources) {
                    if (!written.add(path) || PrivateData.sensitive(path)) continue;
                    if (installer.run("test -L "+quote(path),false).code==0) continue;
                    Exec.Result result = installer.run("cat " + quote(path), false);
                    if (result.code == 0) {
                        write(zip, path.substring(1), safe(result.out,password));
                        if (TRACKED.contains(path)) texts.put(path, result.text());
                        count++;
                    }
                }
                Exec.Result knob = installer.run("tail -4000 " + quote(NATIVE_DIR + "/knob.log"), false);
                if (knob.code == 0 && knob.out.length != 0) {
                    write(zip, NATIVE_DIR.substring(1) + "/knob.log", safe(knob.out,password));
                    count++;
                }
                pending = pendingVersion(texts);
                Exec.Result overview = installer.run("uname -a; ls -l " + RT_DIR + " " + RT_DIR + "/slot-a " +
                        RT_DIR + "/slot-b " + PLUGIN_DIR + " /var/dump /var/dump/save; pidin 2>&1 | " +
                        "grep -e native_service -e nbt_ -e NmeCmdLine", false);
                if (pending!=null && !pending.matches("[A-Za-z0-9.+_-]{1,128}")) pending=null;
                zip.putNextEntry(new ZipEntry("overview.txt"));
                if (pending != null) zip.write(("installed, not running yet: " + pending + "\n")
                        .getBytes(java.nio.charset.StandardCharsets.UTF_8));
                zip.write(safe(overview.out,password));
                zip.closeEntry();
                write(zip,"slog.txt",safe(installer.run("sloginfo 2>/dev/null | tail -3000",false).out,password));
                StringBuilder log = new StringBuilder("AACP Companion • diagnostic export\n");
                for (int i=0;i<history.length();i++) {
                    JSONObject row=history.optJSONObject(i);
                    if (row==null || !Set.of("install","restore","switch","uninstall").contains(row.optString("action"))) continue;
                    log.append(row.optLong("at")).append(" ").append(row.optString("action"))
                            .append(row.optBoolean("success") ? " ok\n" : " interrupted\n");
                }
                write(zip,"companion.log",log.toString().getBytes(StandardCharsets.UTF_8));
            }
            op.check();
            Files.move(temp, target, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        } finally {
            Files.deleteIfExists(temp);
        }
        op.log(count + " files saved: " + target);
        if (pending != null) {
            op.log("Note: version " + pending + " is installed but not running yet, so these logs are of the old one. " +
                    "Reboot the head unit first (the \"Reboot head unit\" button), then save the logs again.");
        }
    }

    private static byte[] safe(byte[] data, byte[] password) {
        return PrivateData.contains(data,password) ? Installer.ascii("[credentials omitted]\n") : data;
    }

    private static void write(ZipOutputStream zip, String name, byte[] data) throws IOException {
        zip.putNextEntry(new ZipEntry(name));
        zip.write(data);
        zip.closeEntry();
    }

    private static List<String> newestLogs(List<String> names, String kind) {
        Pattern pattern = Pattern.compile(Pattern.quote(kind) + "-([0-9]+)\\.log");
        Map<String, BigInteger> sessions = new HashMap<>();
        List<String> found = new ArrayList<>();
        for (String name : names) {
            Matcher matcher = pattern.matcher(name);
            if (matcher.matches()) {
                sessions.put(name, new BigInteger(matcher.group(1)));
                found.add(name);
            }
        }
        found.sort(Comparator.<String, BigInteger>comparing(sessions::get).thenComparing(Comparator.naturalOrder()));
        return found.subList(Math.max(0, found.size() - 2), found.size());
    }

    private static String pendingVersion(Map<String, String> texts) {
        Map<String, String> info = new HashMap<>();
        for (String line : texts.getOrDefault(SLOT_INFO, "").split("\\R")) {
            int at = line.indexOf('=');
            if (at >= 0) info.put(line.substring(0, at), line.substring(at + 1));
        }
        String now = Installer.selectedSlot(texts.getOrDefault(SLOT_FILE, ""));
        String installed = texts.getOrDefault(now.equals("a") ? SLOT_A_VERSION : SLOT_B_VERSION, "")
                .strip().split("\\R", 2)[0].strip();
        if (installed.isEmpty()) return null;
        if (!info.containsKey("running") || !now.equals(info.get("selected"))) return installed;
        String started = null;
        for (String line : texts.getOrDefault(BOOT_LOG, "").split("\\R")) {
            if (line.startsWith("version ")) {
                String[] words = Installer.words(line);
                if (words.length > 1) started = words[1];
            }
        }
        return now.equals(info.get("running")) && started != null && !installed.equals(started) ? installed : null;
    }
}
