package org.nbtaacp.companion;

import java.io.*;
import java.net.*;
import java.nio.file.*;
import java.util.*;
import org.json.*;

final class ReleaseTests {
    static class Fake extends HttpURLConnection {
        final Map<String,String> headers = new HashMap<>();
        final byte[] data;
        Fake(URL url, int status, byte[] data) { super(url); responseCode=status; this.data=data; }
        public int getResponseCode() { return responseCode; }
        public String getHeaderField(String key) { return headers.get(key); }
        public InputStream getInputStream() { return new ByteArrayInputStream(data); }
        public void disconnect() {}
        public void connect() {}
        public boolean usingProxy() { return false; }
    }

    interface Test { void run() throws Exception; }
    static void reject(Test action, String text) throws Exception {
        try { action.run(); throw new AssertionError(text); }
        catch (IOException e) { assert e.getMessage().contains(text) : e; }
    }

    static void run(Path root) throws Exception {
        byte[] zip = Files.readAllBytes(root.resolve("release.zip"));
        String release = "{'tag_name':'v2','body':'<b>plain</b>','assets':[" +
                "{'name':'test-python.zip','size':" + zip.length + ",'browser_download_url':'https://github.com/file'}," +
                "{'name':'SHA256SUMS.txt','browser_download_url':'https://github.com/sums'}]}";
        JSONObject cache = new JSONObject();
        Queue<Fake> responses = new ArrayDeque<>();
        Releases client = new Releases(cache, url -> {
            if (responses.isEmpty()) throw new IOException("Offline");
            Fake response = responses.remove();
            assert response.getURL().equals(url) : url;
            return response;
        });
        URL latest = new URL("https://api.github.com/repos/valinet/nbt-aacp/releases/latest");
        Fake first = new Fake(latest,200,Installer.ascii(release));
        first.headers.put("ETag","v2");
        responses.add(first);
        Releases.Release item = client.check(Releases.DEFAULT,false,false);
        assert item.version.equals("2") && item.notes.equals("<b>plain</b>");
        assert client.check(Releases.DEFAULT,false,false).version.equals("2");
        Fake cached = new Fake(latest,304,Exec.EMPTY);
        responses.add(cached);
        assert client.check(Releases.DEFAULT,false,true).version.equals("2");
        assert "v2".equals(cached.getRequestProperty("If-None-Match"));
        responses.add(new Fake(new URL("https://api.github.com/repos/user/repo/releases"),200,
                Installer.ascii("[{'draft':true}," + release.replace("v2","v3-beta") + "]")));
        assert client.check("user/repo",true,true).version.equals("3-beta");
        reject(() -> client.check(Releases.DEFAULT,false,true),"Offline");
        Path temp = Files.createDirectory(root.resolve("downloads"));
        try (CompanionApi api = new CompanionApi(temp,new CompanionApi.PinStore() {
            public String load(String id) { throw new AssertionError(); }
            public String pinIfAbsent(String id,String pin) { throw new AssertionError(); }
        })) {
            Fake redirect = new Fake(new URL(item.sums),302,Exec.EMPTY);
            redirect.headers.put("Location","https://github.com.invalid/bad");
            responses.add(redirect);
            reject(() -> client.download(item,api,(a,b)->{}),"Untrusted");
            String suffix = "  test-python.zip\n";
            responses.add(new Fake(new URL(item.sums),200,Installer.ascii("0".repeat(64)+suffix)));
            responses.add(new Fake(new URL(item.url),200,zip));
            reject(() -> client.download(item,api,(a,b)->{}),"does not match");
            try (java.util.stream.Stream<Path> paths = Files.list(temp)) { assert paths.count()==0; }
            String hash = ReleaseZip.hex(ReleaseZip.sha256().digest(zip));
            responses.add(new Fake(new URL(item.sums),200,Installer.ascii(hash+suffix)));
            Fake asset = new Fake(new URL(item.url),302,Exec.EMPTY);
            asset.headers.put("Location","https://release-assets.githubusercontent.com/github-production-release-asset/1/file");
            responses.add(asset);
            responses.add(new Fake(new URL("https://release-assets.githubusercontent.com/github-production-release-asset/1/file"),200,zip));
            assert client.download(item,api,(a,b)->{}).fileCount==26;
        }
        Fake limited = new Fake(latest,429,Exec.EMPTY);
        limited.headers.put("Retry-After","120");
        responses.add(limited);
        reject(() -> client.check(Releases.DEFAULT,false,true),"429");
        assert client.waitUntil()>System.currentTimeMillis()+110000;
        reject(() -> client.check(Releases.DEFAULT,false,true),"rate limit");
        System.out.println("Fake GitHub passed (latest, cache, ETag/304, preview, offline, redirects, checksum, 429/backoff)");
    }
}
