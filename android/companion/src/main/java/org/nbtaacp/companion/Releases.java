package org.nbtaacp.companion;

import org.json.*;
import java.io.*;
import java.net.*;
import java.nio.file.*;
import java.nio.charset.StandardCharsets;
import java.time.ZonedDateTime;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.List;
import java.util.function.BiConsumer;
import javax.net.ssl.HttpsURLConnection;

/** Public releases only. No credentials, cookies or redirects across the API/download boundary. */
final class Releases {
    /** Release assets: github.com redirects to release-assets.githubusercontent.com (seen 2026-12); older paths used
     *  objects.githubusercontent.com. Nothing else is followed. The SHA256SUMS.txt check still applies to every file. */
    static final java.util.Set<String> DOWNLOAD_HOSTS = new java.util.HashSet<>(java.util.Arrays.asList(
            "github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com"));

    static final String DEFAULT = "valinet/nbt-aacp";
    interface Server { HttpURLConnection open(URL url) throws IOException; }
    private final Server server;
    private final JSONObject cache;

    Releases(JSONObject cache) { this(cache, url -> (HttpsURLConnection)url.openConnection()); }
    Releases(JSONObject cache, Server server) { this.cache = cache; this.server = server; }

    static boolean valid(String repo) {
        return repo.matches("[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9_.-]{1,100}") && !repo.endsWith("/.") && !repo.endsWith("/..");
    }

    long waitUntil() { return cache.optLong("wait"); }

    static final class Release {
        final String version, notes, name, url, sums, date;
        final boolean preview;
        final long size;
        Release(JSONObject json) throws JSONException, IOException {
            this(json,null);
        }
        Release(JSONObject json, String appVersion) throws JSONException, IOException {
            version = appVersion!=null ? appVersion : json.getString("tag_name").replaceFirst("^v", "");
            date = json.isNull("published_at") ? "" : json.optString("published_at").split("T")[0];
            preview = json.optBoolean("prerelease");
            notes = json.isNull("body") ? "" : json.optString("body");
            JSONObject asset = null, sha = null;
            JSONArray assets = json.getJSONArray("assets");
            for (int i=0; i<assets.length(); i++) {
                JSONObject file = assets.getJSONObject(i);
                String leaf = file.getString("name"), low = leaf.toLowerCase(java.util.Locale.ROOT);
                if (appVersion!=null) {
                    if (leaf.matches("AACP-Companion-[A-Za-z0-9_.+-]+[.]apk")) asset = file;
                } else if (low.endsWith(".zip") && low.contains("python") &&
                        (asset == null || (low.endsWith("-python.zip") && !asset.getString("name").toLowerCase(java.util.Locale.ROOT).endsWith("-python.zip"))))
                    asset = file;
                if (leaf.equals("SHA256SUMS.txt")) sha = file;
            }
            if (asset == null || sha == null) throw new IOException("Missing release assets.");
            name = asset.getString("name");
            size = asset.getLong("size");
            if (size <= 0 || size > (appVersion==null ? ReleaseZip.MAX_ZIP : 64L<<20)) throw new IOException("Invalid release size.");
            url = asset.getString("browser_download_url");
            sums = sha.getString("browser_download_url");
        }
    }

    Release check(String repo, boolean preview, boolean force) throws Exception {
        return check(repo,preview,force,false);
    }

    // Keep a bounded set of URL-specific validators across source changes.
    private JSONObject entry(String path) throws JSONException {
        JSONObject entries = cache.optJSONObject("entries");
        if (entries == null) {
            entries = new JSONObject();
            cache.put("entries",entries);
        }
        if (!entries.has(path)) {
            if (entries.length() >= 8) entries.remove(entries.keys().next());
            entries.put(path,new JSONObject());
        }
        return entries.getJSONObject(path);
    }

    List<Release> list(String repo, boolean preview) throws Exception {
        if (!valid(repo)) throw new IOException("Invalid release source.");
        String path = "https://api.github.com/repos/" + repo + "/releases?per_page=15";
        JSONObject saved = entry(path);
        JSONArray rows = saved.optJSONArray("rows");
        HttpURLConnection http = open(new URL(path),true,rows == null ? "" : saved.optString("etag"));
        try {
            if (http.getResponseCode() != 304) {
                JSONArray body = new JSONArray(new String(read(http,4<<20),StandardCharsets.UTF_8));
                rows = new JSONArray();
                for (int i=0; i<body.length(); i++) {
                    JSONObject row = body.optJSONObject(i);
                    if (row == null || row.optBoolean("draft")) continue;
                    try {
                        new Release(row);
                        row.remove("body");
                        rows.put(row);
                    } catch (IOException | JSONException ignored) {
                        // A release may contain only a Windows installer or Companion APK.
                    }
                }
                saved.put("rows",rows).put("etag",http.getHeaderField("ETag"));
            }
            List<Release> result = new ArrayList<>();
            for (int i=0; i<rows.length() && result.size()<10; i++) {
                JSONObject row = rows.getJSONObject(i);
                if (preview || !row.optBoolean("prerelease")) result.add(new Release(row));
            }
            return result;
        } finally { http.disconnect(); }
    }

    // Ignore ambiguous tags shared by two presets. Never compare numeric prefixes here.
    JSONObject matches(JSONArray presets) throws JSONException {
        JSONObject result = new JSONObject();
        JSONObject entries = cache.optJSONObject("entries");
        if (entries == null) return result;
        for (int i=0; i<presets.length(); i++) {
            String repo = presets.getJSONObject(i).getString("repo");
            String path = "https://api.github.com/repos/" + repo + "/releases";
            for (String suffix : new String[]{"","/latest","?per_page=15"}) {
                JSONObject saved = entries.optJSONObject(path+suffix);
                if (saved == null) continue;
                JSONArray rows = saved.optJSONArray("rows");
                if (rows == null) rows = new JSONArray().put(saved.optJSONObject("release"));
                for (int j=0; j<rows.length(); j++) {
                    JSONObject row = rows.optJSONObject(j);
                    if (row==null) continue;
                    String tag = row.optString("tag_name").replaceFirst("^v","");
                    if (!tag.isEmpty()) result.put(tag,repo.equals(result.optString(tag,repo)) ? repo : "");
                }
            }
        }
        return result;
    }

    Release cachedApp(String repo) throws Exception {
        if (!("app:https://api.github.com/repos/"+repo+"/releases").equals(cache.optString("path"))) return null;
        JSONObject row = cache.optJSONObject("release");
        return row==null ? null : new Release(row,AppUpdate.version(row));
    }

    Release checkApp(String repo, boolean force) throws Exception {
        return check(repo,true,force,true);
    }

    private Release check(String repo, boolean preview, boolean force, boolean app) throws Exception {
        if (!valid(repo)) throw new IOException("Invalid release source.");
        String path = "https://api.github.com/repos/" + repo + "/releases" + (preview ? "" : "/latest");
        long now = System.currentTimeMillis();
        String key = app ? "app:" + path : path;
        JSONObject saved = app ? cache : entry(path);
        JSONObject previous = key.equals(saved.optString("path")) ? saved.optJSONObject("release") : null;
        if (waitUntil() > now) throw new IOException("GitHub rate limit.");
        if (!force && previous != null && saved.optLong("next") > now)
            return app ? new Release(previous,AppUpdate.version(previous)) : new Release(previous);
        HttpURLConnection http;
        try { http = open(new URL(path), true, previous == null ? "" : saved.optString("etag")); }
        catch (IOException e) {
            if (!preview && "GitHub HTTP 404".equals(e.getMessage()))
                throw new IOException("No stable release found. If this source only publishes pre-releases, turn on Include pre-releases.");
            throw e;
        }
        try {
            JSONObject item = previous;
            if (http.getResponseCode() != 304) {
                String body = new String(read(http, 4<<20), StandardCharsets.UTF_8);
                if (app) {
                    item = AppUpdate.select(new JSONArray(body));
                    if (item==null) {
                        saved.remove("release");
                        saved.remove("etag");
                        return null;
                    }
                } else if (preview) {
                    JSONArray list = new JSONArray(body);
                    item = null;
                    for (int i=0; i<list.length(); i++) {
                        JSONObject row = list.getJSONObject(i);
                        if (!row.optBoolean("draft")) { item = row; break; }
                    }
                } else item = new JSONObject(body);
            }
            if (item == null) throw new IOException("No release found.");
            Release result = app ? new Release(item,AppUpdate.version(item)) : new Release(item);
            if (http.getResponseCode()!=304) saved.put("etag",http.getHeaderField("ETag"));
            saved.put("path",key).put("release",item).put("next",now + 4*3600000L);
            return result;
        } finally { http.disconnect(); }
    }

    CompanionApi.Inspection download(Release release, CompanionApi api, BiConsumer<Long,Long> progress) throws Exception {
        return download(release,progress,(body,sums) -> api.inspectZip(body,release.name,sums,null));
    }

    Path downloadApp(Release release, Path directory, BiConsumer<Long,Long> progress) throws Exception {
        Path apk = Files.createTempFile(directory,"companion-", ".apk");
        try {
            return download(release,progress,(body,sums) -> {
                String expected = ReleaseZip.publishedDigest(release.name,sums,new Operation(s -> {}));
                java.security.MessageDigest hash = ReleaseZip.sha256();
                try (OutputStream out = new java.security.DigestOutputStream(Files.newOutputStream(apk),hash)) {
                    byte[] buffer = new byte[32768];
                    for (int n; (n=body.read(buffer,0,buffer.length))!=-1;) out.write(buffer,0,n);
                }
                if (!ReleaseZip.hex(hash.digest()).equals(expected)) throw new IOException("checksum");
                return apk;
            });
        } catch (Exception e) {
            Files.deleteIfExists(apk);
            throw e;
        }
    }

    private interface Reader<T> { T read(InputStream body, InputStream sums) throws Exception; }

    private <T> T download(Release release, BiConsumer<Long,Long> progress, Reader<T> reader) throws Exception {
        HttpURLConnection sums = open(new URL(release.sums),false,"");
        byte[] digest;
        try { digest = read(sums, 65536); }
        finally { sums.disconnect(); }
        HttpURLConnection file = open(new URL(release.url),false,"");
        try (InputStream body = new FilterInputStream(file.getInputStream()) {
            long received, last;
            @Override public int read(byte[] data, int offset, int count) throws IOException {
                int n = super.read(data,offset,count);
                if (n > 0) received += n;
                if (received > release.size || (n < 0 && received != release.size))
                    throw new IOException("Incomplete release download.");
                if (received-last >= 65536 || n < 0) {
                    progress.accept(received,release.size);
                    last = received;
                }
                return n;
            }
        }) {
            return reader.read(body,new ByteArrayInputStream(digest));
        } finally { file.disconnect(); }
    }

    private HttpURLConnection open(URL url, boolean api, String etag) throws Exception {
        if (waitUntil() > System.currentTimeMillis()) throw new IOException("GitHub rate limit.");
        for (int hop=0; hop<6; hop++) {
            String host = url.getHost();
            if (!url.getProtocol().equals("https") || url.getUserInfo()!=null ||
                    (url.getPort()!=-1 && url.getPort()!=443) ||
                    !(api ? host.equals("api.github.com") : DOWNLOAD_HOSTS.contains(host)))
                throw new IOException("Untrusted download destination.");
            HttpURLConnection c = server.open(url);
            boolean keep = false;
            try {
                c.setConnectTimeout(10000);
                c.setReadTimeout(20000);
                c.setUseCaches(false);
                c.setInstanceFollowRedirects(false);
                c.setRequestProperty("User-Agent","AACP-Companion");
                if (!etag.isEmpty()) c.setRequestProperty("If-None-Match",etag);
                int status = c.getResponseCode();
                if (status == 429 || status == 403 || "0".equals(c.getHeaderField("X-RateLimit-Remaining")) ||
                        c.getHeaderField("Retry-After") != null) {
                    long now = System.currentTimeMillis();
                    long reset = c.getHeaderFieldLong("X-RateLimit-Reset",0)*1000L;
                    String retry = c.getHeaderField("Retry-After");
                    if (retry != null) {
                        try { reset = Math.max(reset,now + 1000L*Long.parseLong(retry)); }
                        catch (NumberFormatException e) {
                            reset = Math.max(reset,ZonedDateTime.parse(retry, DateTimeFormatter.RFC_1123_DATE_TIME)
                                    .toInstant().toEpochMilli());
                        }
                    }
                    cache.put("wait",reset > now ? reset : now + 3600000L);
                }
                if (status==200 || (api && status==304)) { keep=true; return c; }
                if (!api && (status==301 || status==302 || status==303 || status==307 || status==308)) {
                    url = new URL(url,c.getHeaderField("Location"));
                    continue;
                }
                throw new IOException("GitHub HTTP " + status);
            } finally { if (!keep) c.disconnect(); }
        }
        throw new IOException("Too many redirects.");
    }

    private static byte[] read(HttpURLConnection c, int max) throws IOException {
        try (InputStream in = c.getInputStream()) {
            byte[] data = in.readNBytes(max+1);
            if (data.length > max) throw new IOException("Response too large.");
            return data;
        }
    }
}
