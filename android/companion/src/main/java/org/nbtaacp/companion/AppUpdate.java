package org.nbtaacp.companion;

import java.io.IOException;
import java.util.Set;
import java.util.regex.*;
import org.json.*;

final class AppUpdate {
    static final String SOURCE = "willytheazn/nbt-aacp";
    private static final Pattern TAG = Pattern.compile("companion-(?:[A-Za-z0-9_]+-)*v?([0-9]+(?:[.][0-9]+)+)");

    static int compare(String left, String right) {
        String[] a = left.split("[.]"), b = right.split("[.]");
        for (int i=0; i<Math.max(a.length,b.length); i++) {
            String x = i<a.length ? a[i].replaceFirst("^0+","") : "";
            String y = i<b.length ? b[i].replaceFirst("^0+","") : "";
            if (x.length()!=y.length()) return Integer.compare(x.length(),y.length());
            if (!x.equals(y)) return x.compareTo(y);
        }
        return 0;
    }

    static JSONObject select(JSONArray list) throws JSONException {
        JSONObject best = null;
        String version = null;
        for (int i=0; i<list.length(); i++) {
            JSONObject row = list.getJSONObject(i);
            Matcher tag = TAG.matcher(row.optString("tag_name"));
            if (row.optBoolean("draft") || !tag.matches()) continue;
            if (version!=null && compare(tag.group(1),version)<=0) continue;
            try {
                new Releases.Release(row,tag.group(1));
                best = row;
                version = tag.group(1);
            } catch (JSONException | IOException invalid) { /* Ignore incomplete releases. */ }
        }
        return best;
    }

    static String version(JSONObject row) throws JSONException, IOException {
        Matcher tag = TAG.matcher(row.getString("tag_name"));
        if (!tag.matches()) throw new IOException("Invalid Companion tag.");
        return tag.group(1);
    }

    interface Package {
        String name();
        Set<String> signers();
        long code();
    }

    static void verify(Package installed, Package candidate) throws IOException {
        if (candidate==null || !installed.name().equals(candidate.name())) throw new IOException("package");
        if (installed.signers().isEmpty() || !installed.signers().equals(candidate.signers()))
            throw new IOException("signature");
        if (candidate.code()<=installed.code()) throw new IOException("versionCode");
    }
}
