package org.nbtaacp.companion;

import java.io.*;
import java.nio.file.*;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import org.json.*;

/** Append-only, private to the phone. Never record commands, messages, credentials or ZIP paths. */
final class History {
    private final Path file;

    History(Path root) { file = root.resolve("history.jsonl"); }

    static JSONObject event(String action, String slot, String version, BuildSource source) throws JSONException {
        return new JSONObject().put("at",System.currentTimeMillis()).put("action",action)
                .put("slot",slot).put("version",version).put("name",source==null ? "" : source.name);
    }

    static JSONObject event(String action, String slot, Slots state) throws JSONException {
        Slots.Card card = slot.equals("a") ? state.a : state.b;
        return event(action,slot,card.version,card.source);
    }

    void append(JSONObject event, String id, boolean success) throws IOException, JSONException {
        Files.createDirectories(file.getParent());
        event.put("id",id).put("success",success);
        try (FileOutputStream out = new FileOutputStream(file.toFile(),true)) {
            out.write((event+"\n").getBytes(StandardCharsets.UTF_8));
            out.getFD().sync();
        }
    }

    JSONArray recent() throws IOException {
        ArrayDeque<JSONObject> rows = new ArrayDeque<>();
        if (Files.exists(file)) try (BufferedReader reader = Files.newBufferedReader(file)) {
            for (String line; (line=reader.readLine())!=null;) {
                if (line.isBlank()) continue;
                try { rows.addFirst(new JSONObject(line)); }
                catch (JSONException incomplete) { continue; }
                if (rows.size()>500) rows.removeLast();
            }
        }
        return new JSONArray(rows);
    }
}
