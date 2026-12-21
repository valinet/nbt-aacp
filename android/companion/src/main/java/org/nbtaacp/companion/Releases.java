package org.nbtaacp.companion;

import org.json.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.time.ZonedDateTime;
import java.time.format.DateTimeFormatter;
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
        final String version, notes, name, url, sums;
        final long size;
        Release(JSONObject json) throws JSONException, IOException {
            version = json.getString("tag_name").replaceFirst("^v", "");
            notes = json.isNull("body") ? "" : json.optString("body");
            JSONObject zip = null, sha = null;
            JSONArray assets = json.getJSONArray("assets");
            for (int i=0; i<assets.length(); i++) {
                JSONObject file = assets.getJSONObject(i);
                String leaf = file.getString("name"), low = leaf.toLowerCase(java.util.Locale.ROOT);
                // Upstream: NBT-AndroidAuto-Installer-<v>-python.zip. Forks vary (e.g. NBT-AndroidAuto-Python-<v>.zip).
                if (low.endsWith(".zip") && low.contains("python") &&
                        (zip == null || (low.endsWith("-python.zip") && !zip.getString("name").toLowerCase(java.util.Locale.ROOT).endsWith("-python.zip"))))
                    zip = file;
                if (leaf.equals("SHA256SUMS.txt")) sha = file;
            }
            if (zip == null || sha == null) throw new IOException("Missing release assets.");
            name = zip.getString("name");
            size = zip.getLong("size");
            if (size <= 0 || size > ReleaseZip.MAX_ZIP) throw new IOException("Invalid release size.");
            url = zip.getString("browser_download_url");
            sums = sha.getString("browser_download_url");
        }
    }

    Release check(String repo, boolean preview, boolean force) throws Exception {
        if (!valid(repo)) throw new IOException("Invalid release source.");
        String path = "https://api.github.com/repos/" + repo + "/releases" + (preview ? "" : "/latest");
        long now = System.currentTimeMillis();
        JSONObject previous = path.equals(cache.optString("path")) ? cache.optJSONObject("release") : null;
        if (waitUntil() > now) throw new IOException("GitHub rate limit.");
        if (!force && previous != null && cache.optLong("next") > now) return new Release(previous);
        HttpURLConnection http;
        try { http = open(new URL(path), true, previous == null ? "" : cache.optString("etag")); }
        catch (IOException e) {
            if (!preview && "GitHub HTTP 404".equals(e.getMessage()))
                throw new IOException("No stable release found. If this source only publishes pre-releases, turn on Include pre-releases.");
            throw e;
        }
        try {
            JSONObject item = previous;
            if (http.getResponseCode() != 304) {
                String body = new String(read(http, 4<<20), StandardCharsets.UTF_8);
                if (preview) {
                    JSONArray list = new JSONArray(body);
                    item = null;
                    for (int i=0; i<list.length(); i++) {
                        JSONObject row = list.getJSONObject(i);
                        if (!row.optBoolean("draft")) { item = row; break; }
                    }
                } else item = new JSONObject(body);
            }
            if (item == null) throw new IOException("No release found.");
            Release result = new Release(item);
            if (http.getResponseCode()!=304) cache.put("etag",http.getHeaderField("ETag"));
            cache.put("path",path).put("release",item).put("next",now + 4*3600000L);
            return result;
        } finally { http.disconnect(); }
    }

    CompanionApi.Inspection download(Release release, CompanionApi api, BiConsumer<Long,Long> progress) throws Exception {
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
            return api.inspectZip(body,release.name,new ByteArrayInputStream(digest),null);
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
