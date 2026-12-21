package org.nbtaacp.companion;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

final class ReleaseZip implements Closeable {
    static final long MAX_ZIP = 128L << 20;
    private static final long MAX_EXPANDED = 192L << 20;
    private static final int MAX_FILE = 32 << 20;
    private static final int MAX_ENTRIES = 1024;
    private static final int MAX_MANIFEST = 256 << 10;
    private static final int MAX_CHECKSUMS = 64 << 10;
    static final String OLD_PAYLOAD = "The package is from before the slots (2026-12-06): rebuild it with make_payload.py.";

    private static final Set<String> SLOT_FILES = Set.of(
            "native_service", "oneplus_native", "nbt_knob", "nbt_hwvideo", "decode_runner", "nbt_cluster",
            "accessory_window", "fifo_http", "cert.pem", "key.pem", "ca.pem", "boot.sh", "restart.sh",
            "gpu-watch.sh", "a2i-shim.sh", "libNbtAndroidAutoMain.so", "NbtAndroidAuto.xml",
            "NbtAndroidAuto_ALL_Texts.zip", "NbtAndroidAuto_ALL_Images.zip");
    private static final Set<String> PLUGIN_FILES = Set.of("libNbtAndroidAuto.so", "NbtAndroidAuto.manifest");
    private static final Set<String> SHARED_FILES = Set.of("carplay.oem-icon.png", "wifi.conf.default",
            "wifi-firmware/rtl8821aufw.bin", "wifi-firmware/rtl8821aufw.bin.licence.txt");
    private static final Set<String> PROTECTED_SLOT_NAMES = Set.of("version", "source", "source.tmp", "unproven", "proven", "VERSION",
            "usblink.key", "usblink-on", "usblink-off", "slot", "vid.dpi", "disabled", "gateway");

    static final class FileEntry {
        final ZipEntry zipEntry;
        final String target;
        final String mode;

        FileEntry(ZipEntry zipEntry, String target, String mode) {
            this.zipEntry = zipEntry;
            this.target = target;
            this.mode = mode;
        }
    }

    private final Path staged;
    private final ZipFile zip;
    final String version, hash;
    final BuildSource source;
    final List<FileEntry> files;

    private ReleaseZip(Path staged, ZipFile zip, String version, List<FileEntry> files, String filename, String hash) {
        this.hash=hash;
        this.staged = staged;
        this.zip = zip;
        this.version = version;
        this.source = BuildSource.local(filename);
        this.files = List.copyOf(files);
    }

    static ReleaseZip inspect(Path cache, InputStream archive, String filename, InputStream checksums, Operation op)
            throws IOException {
        String expected = checksums == null ? null : expectedDigest(filename, checksums, op);
        Path staged = Files.createTempFile(cache, "release-", ".zip");
        ZipFile zip = null;
        boolean accepted = false;
        try {
            MessageDigest digest = sha256();
            try (OutputStream out = Files.newOutputStream(staged)) {
                copy(archive, out, digest, MAX_ZIP, op);
            }
            String hash=hex(digest.digest());
            if (expected != null && !hash.equals(expected)) throw new InstallException("Release ZIP SHA-256 does not match.");
            checkZipMetadata(staged, op);
            zip = new ZipFile(staged.toFile(), StandardCharsets.UTF_8);
            Map<String, ZipEntry> entries = index(zip, op);
            String manifestPath = manifestPath(entries);
            String prefix = manifestPath.substring(0, manifestPath.length() - "manifest.json".length());
            JSONObject manifest;
            try (InputStream in = zip.getInputStream(entries.get(manifestPath))) {
                manifest = new JSONObject(new String(read(in, MAX_MANIFEST, op), StandardCharsets.UTF_8));
            }
            if (!"slots".equals(manifest.optString("layout"))) throw new InstallException(OLD_PAYLOAD);
            String version = manifest.getString("version");
            if (!version.matches("[A-Za-z0-9][A-Za-z0-9.+_-]{0,127}")) {
                throw new InstallException("Invalid payload version.");
            }
            List<FileEntry> files = manifestFiles(zip, entries, prefix, manifest.getJSONArray("files"), op);
            accepted = true;
            return new ReleaseZip(staged, zip, version, files, filename, hash);
        } catch (JSONException | IllegalArgumentException e) {
            throw new InstallException("Invalid release manifest.", e);
        } finally {
            if (!accepted) {
                try {
                    if (zip != null) zip.close();
                } finally {
                    Files.deleteIfExists(staged);
                }
            }
        }
    }

    private static List<FileEntry> manifestFiles(ZipFile zip, Map<String, ZipEntry> entries, String prefix,
            JSONArray manifest, Operation op) throws IOException, JSONException {
        if (manifest.length() > MAX_ENTRIES) throw new InstallException("Too many manifest entries.");
        Set<String> sources = new HashSet<>();
        Set<String> targets = new HashSet<>();
        List<FileEntry> files = new ArrayList<>();
        for (int i = 0; i < manifest.length(); i++) {
            op.check();
            JSONObject row = manifest.getJSONObject(i);
            String source = row.getString("source");
            String target = row.getString("target");
            String mode = row.getString("mode");
            String expected = row.getString("sha256");
            validateTarget(source, target);
            if (!mode.matches("[0-7]{3}") || !expected.matches("[a-f0-9]{64}") ||
                    !sources.add(source) || !targets.add(target)) {
                throw new InstallException("Invalid or repeated payload entry: " + source);
            }
            ZipEntry entry = entries.get(prefix + source);
            if (entry == null || entry.isDirectory()) throw new InstallException("Payload missing: " + source);
            if (row.has("size") && row.getLong("size") != entry.getSize()) {
                throw new InstallException("Payload damaged: " + source);
            }
            MessageDigest digest = sha256();
            try (InputStream in = zip.getInputStream(entry)) {
                long actual = copy(in, null, digest, MAX_FILE, op);
                if (actual != entry.getSize() || !hex(digest.digest()).equals(expected)) {
                    throw new InstallException("Payload damaged: " + source);
                }
            }
            files.add(new FileEntry(entry, target, mode));
        }
        for (String slot : SLOT_FILES) {
            if (!sources.contains("slot/" + slot)) throw new InstallException("Payload missing: slot/" + slot);
        }
        for (String plugin : PLUGIN_FILES) {
            if (!sources.contains("plugin/" + plugin)) throw new InstallException("Payload missing: plugin/" + plugin);
        }
        return files;
    }

    private static void validateTarget(String source, String target) throws InstallException {
        int split = source.indexOf('/');
        if (split < 1) throw new InstallException("Invalid payload source: " + source);
        String leaf = source.substring(split + 1);
        String canonical;
        switch (source.substring(0, split)) {
            case "slot":
                if (!leaf.matches("[A-Za-z0-9_][A-Za-z0-9._-]{0,127}") || leaf.endsWith(".tmp") ||
                        PROTECTED_SLOT_NAMES.contains(leaf)) {
                    throw new InstallException("Invalid slot file: " + leaf);
                }
                canonical = "{slot}/" + leaf;
                break;
            case "plugin":
                if (!PLUGIN_FILES.contains(leaf)) throw new InstallException("Invalid loader file: " + leaf);
                canonical = Installer.PLUGIN_DIR + "/" + leaf;
                break;
            case "rt":
                if (!SHARED_FILES.contains(leaf)) throw new InstallException("Unknown shared payload file: " + leaf);
                canonical = Installer.RT_DIR + "/" + leaf;
                break;
            default:
                throw new InstallException("Invalid payload source: " + source);
        }
        if (!canonical.equals(target)) throw new InstallException("Invalid payload target: " + target);
    }

    private static Map<String, ZipEntry> index(ZipFile zip, Operation op) throws IOException {
        Map<String, ZipEntry> entries = new HashMap<>();
        Set<String> names = new HashSet<>();
        long total = 0;
        for (Enumeration<? extends ZipEntry> it = zip.entries(); it.hasMoreElements(); ) {
            op.check();
            ZipEntry entry = it.nextElement();
            String path = entry.getName();
            String name = entry.isDirectory() ? path.substring(0, path.length() - 1) : path;
            long size = entry.getSize();
            if (entries.size() >= MAX_ENTRIES || size < 0 || size > MAX_FILE ||
                    (entry.isDirectory() && size != 0) || (total += size) > MAX_EXPANDED ||
                    !safePath(name) || !names.add(name.toLowerCase(Locale.ROOT))) {
                throw new InstallException("Unsafe, repeated or oversized ZIP entry: " + path);
            }
            entries.put(path, entry);
        }
        for (String path : entries.keySet()) {
            for (int i = path.indexOf('/'); i >= 0; i = path.indexOf('/', i + 1)) {
                if (entries.containsKey(path.substring(0, i))) {
                    throw new InstallException("ZIP entry used as both a file and a folder: " + path);
                }
            }
        }
        return entries;
    }

    private static boolean safePath(String name) {
        if (name.isEmpty() || name.length() > 512 || name.startsWith("/") || name.contains("\\") ||
                name.contains(":") || name.chars().anyMatch(Character::isISOControl)) return false;
        for (String part : name.split("/", -1)) {
            if (part.isEmpty() || part.equals(".") || part.equals("..")) return false;
        }
        return true;
    }

    private static String manifestPath(Map<String, ZipEntry> entries) throws InstallException {
        String found = null;
        for (String name : entries.keySet()) {
            if (name.equals("manifest.json") || name.equals("payload/manifest.json") ||
                    name.matches("[^/]+/payload/manifest\\.json")) {
                if (found != null) throw new InstallException("More than one payload manifest in the ZIP.");
                found = name;
            }
        }
        if (found == null) throw new InstallException("Payload missing: payload/manifest.json");
        return found;
    }

    // ZipEntry does not expose Unix file types. Check the central directory before asking ZipFile to open it.
    private static void checkZipMetadata(Path path, Operation op) throws IOException {
        try (RandomAccessFile file = new RandomAccessFile(path.toFile(), "r")) {
            int length = (int) Math.min(file.length(), 65557);
            byte[] tail = new byte[length];
            long tailStart = file.length() - length;
            file.seek(tailStart);
            file.readFully(tail);
            int eocd = length - 22;
            while (eocd >= 0 && (u32(tail, eocd) != 0x06054b50L ||
                    eocd + 22 + u16(tail, eocd + 20) != length)) eocd--;
            if (eocd < 0 || u16(tail, eocd + 4) != 0 || u16(tail, eocd + 6) != 0) {
                throw new InstallException("Invalid ZIP central directory.");
            }
            int count = u16(tail, eocd + 10);
            long end = tailStart + eocd;
            long offset = u32(tail, eocd + 16);
            if (count != u16(tail, eocd + 8) || count > MAX_ENTRIES || offset + u32(tail, eocd + 12) != end) {
                throw new InstallException("Unsupported or oversized ZIP central directory.");
            }
            byte[] row = new byte[46];
            for (int i = 0; i < count; i++) {
                op.check();
                if (offset + row.length > end) throw new InstallException("Truncated ZIP central directory.");
                file.seek(offset);
                file.readFully(row);
                int type = u16(row, 40) & 0170000;
                if (u32(row, 0) != 0x02014b50L || u16(row, 34) != 0 || (u16(row, 8) & 1) != 0 ||
                        (type != 0 && type != 0100000 && type != 0040000)) {
                    throw new InstallException("ZIP links, special files and encrypted entries are unsupported.");
                }
                offset += row.length + u16(row, 28) + u16(row, 30) + u16(row, 32);
            }
            if (offset != end) throw new InstallException("Invalid ZIP entry count.");
        }
    }

    private static int u16(byte[] bytes, int at) {
        return Byte.toUnsignedInt(bytes[at]) | Byte.toUnsignedInt(bytes[at + 1]) << 8;
    }

    private static long u32(byte[] bytes, int at) {
        return u16(bytes, at) | ((long) u16(bytes, at + 2) << 16);
    }

    private static String expectedDigest(String name, InputStream sums, Operation op) throws IOException {
        if (name == null || !safePath(name) || name.contains("/") || !name.endsWith(".zip")) {
            throw new InstallException("Use the original release ZIP filename.");
        }
        return publishedDigest(name, sums, op);
    }

    static String publishedDigest(String name, InputStream sums, Operation op) throws IOException {
        if (sums == null) throw new InstallException("Select SHA256SUMS.txt from the same release.");
        String expected = null;
        for (String line : new String(read(sums, MAX_CHECKSUMS, op), StandardCharsets.UTF_8).split("\\r?\\n")) {
            if (line.length() >= 66 && (line.charAt(64) == ' ') &&
                    (line.charAt(65) == ' ' || line.charAt(65) == '*') && line.substring(66).equals(name)) {
                String candidate = line.substring(0, 64);
                if (expected != null || !candidate.matches("[A-Fa-f0-9]{64}")) {
                    throw new InstallException("Invalid SHA256SUMS.txt entry for " + name);
                }
                expected = candidate.toLowerCase(Locale.ROOT);
            }
        }
        if (expected == null) throw new InstallException("No published SHA-256 entry for " + name);
        return expected;
    }

    byte[] content(FileEntry file, Operation op) throws IOException {
        try (InputStream in = zip.getInputStream(file.zipEntry)) {
            return read(in, MAX_FILE, op);
        }
    }

    private static byte[] read(InputStream in, int limit, Operation op) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        copy(in, out, null, limit, op);
        return out.toByteArray();
    }

    private static long copy(InputStream in, OutputStream out, MessageDigest digest, long limit, Operation op)
            throws IOException {
        byte[] buffer = new byte[32768];
        long total = 0;
        while (true) {
            op.check();
            int n = in.read(buffer);
            if (n < 0) return total;
            if ((total += n) > limit) throw new InstallException("Release ZIP or entry exceeds the size limit.");
            if (out != null) out.write(buffer, 0, n);
            if (digest != null) digest.update(buffer, 0, n);
        }
    }

    static MessageDigest sha256() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
    }

    static String hex(byte[] bytes) {
        StringBuilder result = new StringBuilder(bytes.length * 2);
        for (byte value : bytes) {
            result.append(Character.forDigit((value >>> 4) & 15, 16));
            result.append(Character.forDigit(value & 15, 16));
        }
        return result.toString();
    }

    @Override
    public void close() throws IOException {
        try {
            zip.close();
        } finally {
            Files.deleteIfExists(staged);
        }
    }
}
