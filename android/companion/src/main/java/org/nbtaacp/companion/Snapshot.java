package org.nbtaacp.companion;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import org.json.*;
import static org.nbtaacp.companion.CommandGuard.quote;
import static org.nbtaacp.companion.Installer.*;

/** One writer (CompanionApi.perform). Publish only complete, verified, host-bound snapshots. */
final class Snapshot {
    static final long CAP = 64L << 20;
    static final int KEEP = 10;
    private static final String MANIFEST = "manifest.json";
    private final Path root;
    private final String host;
    private final long cap;
    private final byte[] password;

    Snapshot(Path root, String host, long cap, byte[] password) {
        this.root = root;
        this.host = hash(host.getBytes(StandardCharsets.UTF_8));
        this.cap = cap;
        this.password = password;
    }

    static String hash(byte[] data) { return ReleaseZip.hex(ReleaseZip.sha256().digest(data)); }

    static Set<String> installPaths(ReleaseZip release, String slot) {
        String dir = RT_DIR+"/slot-"+slot;
        Set<String> paths = new TreeSet<>(List.of(dir,PLUGIN_DIR,SLOT_FILE,RT_DIR+"/plugin.new",RT_DIR+"/plugin.old"));
        for (String name : List.of("disabled","gateway","vid.dpi","VERSION",".write-test"))
            paths.add(RT_DIR+"/"+name);
        for (String name : List.of("unproven","proven","version","source")) paths.add(dir+"/"+name);
        for (ReleaseZip.FileEntry f : release.files) {
            paths.add(f.target.replace("{slot}",dir));
            if (f.target.startsWith("{slot}/")) paths.add(RT_DIR+f.target.substring(6));
        }
        // A failed read-back may leave a partial temporary beside a previously absent file.
        for (String path : new ArrayList<>(paths)) {
            if (!path.equals(dir) && !path.equals(PLUGIN_DIR) && !path.endsWith("/plugin.new") &&
                    !path.endsWith("/plugin.old")) paths.add(path+".tmp");
        }
        return paths;
    }

    private static void validate(String path) throws IOException {
        if (!(path.equals(RT_DIR)||path.startsWith(RT_DIR+"/")||path.equals(PLUGIN_DIR)||path.startsWith(PLUGIN_DIR+"/"))
                || PrivateData.sensitive(path) || path.length()>1024)
            throw new IOException("Invalid snapshot path.");
        for (String part : path.substring(1).split("/",-1))
            if (!part.matches("[A-Za-z0-9_.+-]+") || part.equals(".") || part.equals(".."))
                throw new IOException("Unsupported snapshot path.");
    }

    private static String mode(String line) throws IOException {
        if (!line.matches("[-d][rwx-]{9}.*")) throw new IOException("Unsupported file type or permissions.");
        int bits=0;
        for (int i=1;i<=9;i++) bits=bits*2+(line.charAt(i)=='-'?0:1);
        return String.format(Locale.ROOT,"%03o",bits);
    }

    private static void save(Path path, byte[] bytes) throws IOException {
        try (FileOutputStream out = new FileOutputStream(path.toFile())) {
            out.write(bytes);
            out.getFD().sync();
        }
    }

    private static void delete(Path dir) throws IOException {
        try (DirectoryStream<Path> files = Files.newDirectoryStream(dir)) {
            for (Path file : files) Files.delete(file);
        }
        Files.delete(dir);
    }

    private List<Path> stored() throws IOException {
        List<Path> dirs = new ArrayList<>();
        Files.createDirectories(root);
        try (DirectoryStream<Path> list = Files.newDirectoryStream(root)) {
            for (Path dir : list) {
                if (dir.getFileName().toString().startsWith(".partial-")) delete(dir);
                else if (Files.isDirectory(dir) && Files.exists(dir.resolve(MANIFEST))) dirs.add(dir);
            }
        }
        dirs.sort(Comparator.reverseOrder());
        return dirs;
    }

    private JSONObject read(Path dir) throws IOException, JSONException {
        return new JSONObject(new String(Files.readAllBytes(dir.resolve(MANIFEST)),StandardCharsets.UTF_8));
    }

    JSONArray list() throws IOException, JSONException {
        JSONArray list = new JSONArray();
        for (Path dir : stored()) {
            JSONObject row = read(dir);
            if (host.equals(row.optString("host"))) list.put(row.getJSONObject("event"));
        }
        return list;
    }

    String capture(Installer engine, Collection<String> paths, JSONObject event, String protect)
            throws IOException, JSONException {
        List<Path> dirs = stored();
        String id = System.currentTimeMillis()+"-"+UUID.randomUUID();
        Path stage = Files.createDirectory(root.resolve(".partial-"+id));
        try {
            JSONObject files = new JSONObject();
            TreeSet<String> todo = new TreeSet<>(paths);
            long bytes = 0;
            int n=0;
            while (!todo.isEmpty()) {
                String path = todo.pollFirst();
                if (PrivateData.sensitive(path)) continue;
                validate(path);
                if (files.length()>=4096) throw new IOException("Too many snapshot files.");
                String q=quote(path);
                Exec.Result stat = engine.run("ls -ld "+q,false);
                JSONObject row = new JSONObject();
                files.put(path,row);
                if (stat.code!=0) {
                    engine.run("test ! -e "+q);
                    row.put("kind","absent");
                    continue;
                }
                String line = stat.text().strip();
                row.put("mode",mode(line));
                if (line.startsWith("d")) {
                    row.put("kind","dir");
                    if (path.matches(RT_DIR+"/slot-[ab]")) todo.add(path+"/unproven");
                    for (String child : engine.run("ls -1A "+q).text().split("\\R")) {
                        if (child.isEmpty() || child.equals(".") || child.equals("..")) continue;
                        todo.add(path+"/"+child);
                    }
                } else {
                    byte[] data = engine.run("cat "+q).out;
                    if (PrivateData.contains(data,password)) {
                        files.remove(path);
                        continue;
                    }
                    if ((bytes+=data.length)>cap) throw new IOException("Snapshot exceeds storage limit.");
                    String blob="f"+n++;
                    save(stage.resolve(blob),data);
                    row.put("kind","file").put("blob",blob).put("sha",hash(data));
                }
            }
            if (files.length()==0) throw new IOException("Nothing to snapshot.");
            event.put("id",id).put("bytes",bytes);
            byte[] manifest = new JSONObject().put("event",event).put("host",host).put("files",files)
                    .toString().getBytes(StandardCharsets.UTF_8);
            save(stage.resolve(MANIFEST),manifest);
            bytes+=manifest.length;
            if (bytes>cap || (protect!=null && bytes+size(root.resolve(protect))>cap))
                throw new IOException("Snapshot exceeds storage limit.");
            for (Path dir : dirs) bytes+=size(dir);
            Collections.reverse(dirs);
            int count=dirs.size()+1;
            for (Path dir : dirs) {
                if (bytes<=cap && count<=KEEP) break;
                if (dir.getFileName().toString().equals(protect)) continue;
                bytes-=size(dir);
                delete(dir);
                count--;
            }
            if (bytes>cap) throw new IOException("Snapshot exceeds storage limit.");
            Files.move(stage,root.resolve(id),StandardCopyOption.ATOMIC_MOVE);
            return id;
        } finally { if (Files.exists(stage)) delete(stage); }
    }

    private static long size(Path dir) throws IOException {
        long size=0;
        try (DirectoryStream<Path> files = Files.newDirectoryStream(dir)) {
            for (Path file : files) size+=Files.size(file);
        }
        return size;
    }

    private static int rank(String path) {
        if (path.equals(SLOT_FILE)) return 6;
        if (path.endsWith(".tmp")) return 5;
        if (path.endsWith("/unproven")) return 4;
        if (path.endsWith("/proven")) return 3;
        if (path.endsWith("/version")) return 2;
        return 1;
    }

    private static byte[] blob(Path dir, JSONObject row) throws IOException, JSONException {
        String name = row.getString("blob");
        if (!name.matches("f[0-9]+")) throw new IOException("Invalid snapshot file.");
        byte[] data = Files.readAllBytes(dir.resolve(name));
        if (!hash(data).equals(row.getString("sha"))) throw new IOException("Damaged snapshot.");
        return data;
    }

    JSONObject restore(Installer engine, String id, Slots state) throws IOException, JSONException {
        if (!id.matches("[0-9]{13}-[0-9a-f-]{36}")) throw new IOException("Invalid snapshot.");
        Path dir=root.resolve(id);
        JSONObject manifest=read(dir);
        if (!host.equals(manifest.getString("host"))) throw new IOException("Snapshot belongs to another head unit.");
        JSONObject files=manifest.getJSONObject("files");
        List<String> paths=new ArrayList<>();
        Set<String> slots=new TreeSet<>();
        for (Iterator<String> keys=files.keys(); keys.hasNext();) {
            String path=keys.next();
            validate(path);
            JSONObject row=files.getJSONObject(path);
            String kind=row.getString("kind");
            if (!Set.of("absent","file","dir").contains(kind) || !row.optString("mode","644").matches("[0-7]{3}"))
                throw new IOException("Invalid snapshot entry.");
            if (kind.equals("file")) blob(dir,row);
            if (path.matches(RT_DIR+"/slot-[ab]/.*")) slots.add(path.substring(0,RT_DIR.length()+7));
            paths.add(path);
        }
        JSONObject event=manifest.getJSONObject("event");
        String slot=event.getString("slot");
        Set<String> undo = new TreeSet<>(paths);
        for (String path : paths)
            if (files.getJSONObject(path).getString("kind").equals("file")) undo.add(path+".tmp");
        capture(engine,undo,History.event("restore",slot,state),id);
        for (String folder : slots) {
            engine.run("mkdir -p "+quote(folder)+" && touch "+quote(folder+"/unproven"));
        }
        // Remove abandoned installer temporaries before restoring their final names.
        for (String path : paths) {
            if (!files.has(path+".tmp") && files.getJSONObject(path).getString("kind").equals("file"))
                engine.run("rm -f "+quote(path+".tmp"));
        }
        paths.sort(Comparator.comparingInt(Snapshot::rank).thenComparing(Comparator.naturalOrder()));
        for (String path : paths) {
            JSONObject row=files.getJSONObject(path);
            String kind=row.getString("kind");
            if (kind.equals("absent")) {
                if (path.equals(RT_DIR+"/plugin.new") || path.equals(RT_DIR+"/plugin.old"))
                    engine.run("rm -rf "+quote(path));
                else if (!slots.contains(path) && engine.run("test -d "+quote(path),false).code!=0)
                    engine.run("rm -f "+quote(path));
            } else if (kind.equals("dir")) {
                engine.run("mkdir -p "+quote(path)+" && chmod "+row.getString("mode")+" "+quote(path));
            } else {
                engine.run("mkdir -p "+quote(path.substring(0,path.lastIndexOf('/'))));
                engine.put(blob(dir,row),path,row.getString("mode"));
            }
        }
        // Remove only empty folders created by the original operation. Never delete later user data.
        paths.sort(Comparator.reverseOrder());
        for (String path : paths) {
            if (files.getJSONObject(path).getString("kind").equals("absent") &&
                    (slots.contains(path) || path.equals(RT_DIR) || path.equals(PLUGIN_DIR)))
                engine.run("rmdir "+quote(path),false);
        }
        return event;
    }
}
