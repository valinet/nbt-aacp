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

    private static AppUpdate.Package pkg(String name, long code, String... certs) {
        return new AppUpdate.Package() {
            public String name() { return name; }
            public long code() { return code; }
            public Set<String> signers() { return Set.of(certs); }
        };
    }

    private static void app(Path temp, String fork) throws Exception {
        assert AppUpdate.compare("0.10.0","0.9.9")>0;
        assert AppUpdate.compare("1.02","1.2.0")==0;
        assert AppUpdate.compare("1.0.0","1.0.1")<0;
        assert AppUpdate.compare("2.0","10.0")<0;
        AppUpdate.Package installed = pkg("app",1,"a","b");
        AppUpdate.verify(installed,pkg("app",2,"b","a"));
        reject(() -> AppUpdate.verify(installed,null),"package");
        reject(() -> AppUpdate.verify(installed,pkg("other",2,"a","b")),"package");
        reject(() -> AppUpdate.verify(installed,pkg("app",2,"a")),"signature");
        reject(() -> AppUpdate.verify(installed,pkg("app",2,"a","c")),"signature");
        reject(() -> AppUpdate.verify(installed,pkg("app",1,"a","b")),"versionCode");
        reject(() -> AppUpdate.verify(installed,pkg("app",0,"a","b")),"versionCode");

        String repo = "fork/companion";
        URL url = new URL("https://api.github.com/repos/"+repo+"/releases");
        String row = "{'tag_name':'companion-test-0.10.0','prerelease':true,'assets':["+
                "{'name':'AACP-Companion-test.apk','size':3,'browser_download_url':'https://github.com/app'},"+
                "{'name':'SHA256SUMS.txt','browser_download_url':'https://github.com/sums'}]}";
        String other = row.replace("0.10.0","9.0.0");
        Fake first = new Fake(url,200,Installer.ascii("["+String.join(",",fork,
                other.replace("companion-test-","v"),other.replace("prerelease","draft"),
                other.replace("SHA256SUMS.txt","other"),other.replace("AACP-",""),
                other.replace("size':3","size':999999999"),row.replace("0.10.0","0.9.9"),
                row,row.replace("test-0.10.0","0.2.0"))+"]"));
        first.headers.put("ETag","app");
        Queue<Fake> responses = new ArrayDeque<>();
        responses.add(first);
        JSONObject cache = new JSONObject();
        Releases client = new Releases(cache, request -> {
            Fake next = responses.remove();
            assert request.equals(next.getURL()) : request;
            return next;
        });
        reject(() -> client.checkApp("bad/../repo",true),"Invalid");
        Releases.Release app = client.checkApp(repo,true);
        assert app.version.equals("0.10.0");
        assert client.checkApp(repo,false).version.equals(app.version);
        assert client.cachedApp("another/fork")==null;
        Fake cached = new Fake(url,304,Exec.EMPTY);
        responses.add(cached);
        assert client.checkApp(repo,true).version.equals(app.version);
        assert "app".equals(cached.getRequestProperty("If-None-Match"));
        byte[] bytes = Installer.ascii("apk");
        String digest = ReleaseZip.hex(ReleaseZip.sha256().digest(bytes));
        for (String hash : List.of("0".repeat(64),digest)) {
            responses.add(new Fake(new URL(app.sums),200,Installer.ascii(hash+"  "+app.name+"\n")));
            responses.add(new Fake(new URL(app.url),200,bytes));
            if (!hash.equals(digest)) reject(() -> client.downloadApp(app,temp,(a,b)->{}),"checksum");
            else {
                Path file = client.downloadApp(app,temp,(a,b)->{});
                assert Arrays.equals(Files.readAllBytes(file),bytes);
                Files.delete(file);
            }
            try (java.util.stream.Stream<Path> files = Files.list(temp)) { assert files.count()==0; }
        }
        responses.add(new Fake(url,200,Installer.ascii("["+fork+"]")));
        assert client.checkApp(repo,true)==null;
        assert client.cachedApp(repo)==null;
        Fake limited = new Fake(url,429,Exec.EMPTY);
        limited.headers.put("Retry-After","120");
        responses.add(limited);
        reject(() -> client.checkApp(repo,true),"429");
        reject(() -> client.checkApp(repo,true),"rate limit");
        System.out.println("Companion tags, versions, signer sets, package, versionCode, cache, 304, checksum and backoff passed");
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
        // Fork naming (JayJay3071-style) and an .exe beside it: the Python ZIP is picked.
        String fork = "{'tag_name':'2026.12.14','prerelease':true,'assets':[" +
                "{'name':'NBT-AndroidAuto-Windows-2026.12.14.exe','size':5,'browser_download_url':'https://github.com/exe'}," +
                "{'name':'NBT-AndroidAuto-Python-2026.12.14.zip','size':" + zip.length + ",'browser_download_url':'https://github.com/fork'}," +
                "{'name':'SHA256SUMS.txt','browser_download_url':'https://github.com/sums'}]}";
        Releases.Release forked = new Releases.Release(new JSONObject(fork));
        assert forked.name.equals("NBT-AndroidAuto-Python-2026.12.14.zip") && forked.url.endsWith("/fork") : forked.name;
        URL history = new URL("https://api.github.com/repos/user/repo/releases?per_page=15");
        JSONArray rows = new JSONArray("[{'draft':true},{'assets':[]}," +
                release.replace("SHA256SUMS.txt","other.txt") + "," + fork + "]");
        for (int i=12; i>1; i--) rows.put(new JSONObject(release.replace("v2","v"+i))
                .put("published_at","2026-12-14T12:00:00Z"));
        Fake page = new Fake(history,200,Installer.ascii(rows.toString()));
        page.headers.put("ETag","history");
        responses.add(page);
        List<Releases.Release> recent = client.list("user/repo",true);
        assert recent.size()==10 && recent.get(0).preview && recent.get(0).url.endsWith("/fork");
        assert recent.get(1).date.equals("2026-12-14") && recent.get(9).version.equals("4");
        JSONArray presets = new JSONArray("[{'repo':'user/repo'},{'repo':'valinet/nbt-aacp'}]");
        JSONObject matches = client.matches(presets);
        assert matches.getString("2026.12.14").equals("user/repo");
        assert !matches.has("2026.12.14.0") && matches.getString("2").isEmpty();
        assert !client.matches(new JSONArray("[{'repo':'valinet/nbt-aacp'}]")).has("2026.12.14");
        Fake again = new Fake(latest,304,Exec.EMPTY);
        responses.add(again);
        assert client.check(Releases.DEFAULT,false,true).version.equals("2");
        assert "v2".equals(again.getRequestProperty("If-None-Match"));
        Fake unchanged = new Fake(history,304,Exec.EMPTY);
        responses.add(unchanged);
        recent = client.list("user/repo",false);
        assert "history".equals(unchanged.getRequestProperty("If-None-Match"));
        assert recent.size()==10 && recent.get(0).version.equals("12") && recent.get(9).version.equals("3");
        URL only = new URL("https://api.github.com/repos/fork/only-pre/releases?per_page=15");
        responses.add(new Fake(only,200,Installer.ascii("["+fork+"]")));
        assert client.list("fork/only-pre",false).isEmpty();
        responses.add(new Fake(only,304,Exec.EMPTY));
        assert client.list("fork/only-pre",true).get(0).name.equals(forked.name);
        // Upstream naming wins when both kinds exist.
        Releases.Release both = new Releases.Release(new JSONObject(fork.replace("'assets':[",
                "'assets':[{'name':'x-python.zip','size':1,'browser_download_url':'https://github.com/up'},")));
        assert both.name.equals("x-python.zip");
        // Pre-release-only source with pre-releases off: /latest is 404, the message says what to do.
        responses.add(new Fake(new URL("https://api.github.com/repos/fork/only-pre/releases/latest"),404,Exec.EMPTY));
        reject(() -> client.check("fork/only-pre",false,true),"turn on Include pre-releases");
        responses.add(new Fake(new URL("https://api.github.com/repos/fork/only-pre/releases"),200,Installer.ascii("[" + fork + "]")));
        assert client.check("fork/only-pre",true,true).version.equals("2026.12.14");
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
        app(temp,fork);
        Fake limited = new Fake(history,429,Exec.EMPTY);
        limited.headers.put("Retry-After","120");
        responses.add(limited);
        reject(() -> client.list("user/repo",true),"429");
        assert client.waitUntil()>System.currentTimeMillis()+110000;
        reject(() -> client.check(Releases.DEFAULT,false,true),"rate limit");
        System.out.println("Fake GitHub passed (latest, cache, ETag/304, preview, offline, redirects, checksum, 429/backoff)");
    }
}
