package org.nbtaacp.companion;

import java.io.File;
import java.nio.charset.StandardCharsets;
import org.json.*;

/** Informational only. Never use slot metadata to select a download or a command. */
final class BuildSource {
    final String name, repo, file;

    private BuildSource(String name, String repo, String file) {
        this.name = name;
        this.repo = repo;
        this.file = file;
    }

    static BuildSource local(String filename) {
        String leaf = filename == null ? "" : new File(filename.replace('\\','/')).getName();
        if (!valid(leaf)) leaf = "release.zip";
        return new BuildSource("Local ZIP",null,leaf);
    }

    static BuildSource download(String repo, JSONArray presets) {
        for (int i=0; i<presets.length(); i++) {
            JSONObject row = presets.optJSONObject(i);
            if (row != null && repo.equals(row.optString("repo")))
                return new BuildSource(row.optString("en",repo),repo,null);
        }
        return new BuildSource(repo,repo,null);
    }

    byte[] encode(String version) {
        try {
            JSONObject row = new JSONObject().put("name",name).put("version",version)
                    .put("repo",repo).put("file",file);
            return (row.toString()+"\n").getBytes(StandardCharsets.UTF_8);
        } catch (JSONException e) { throw new IllegalArgumentException(e); }
    }

    private static boolean valid(String value) {
        return !value.isBlank() && value.length()<=255 && value.chars().noneMatch(Character::isISOControl);
    }

    static BuildSource parse(String text, String version) {
        if (version.isEmpty() || text.length()>4096) return null;
        try {
            JSONTokener input = new JSONTokener(text);
            JSONObject row = new JSONObject(input);
            if (input.nextClean()!=0 || !version.equals(row.opt("version"))) return null;
            String name = (String)row.opt("name");
            if (name==null || !valid(name) || row.has("repo")==row.has("file")) return null;
            if (row.has("repo")) {
                String repo = (String)row.get("repo");
                return Releases.valid(repo) ? new BuildSource(name,repo,null) : null;
            }
            String file = (String)row.get("file");
            return name.equals("Local ZIP") && valid(file) && !file.contains("/") && !file.contains("\\")
                    ? local(file) : null;
        } catch (JSONException | ClassCastException ignored) { return null; }
    }
}
