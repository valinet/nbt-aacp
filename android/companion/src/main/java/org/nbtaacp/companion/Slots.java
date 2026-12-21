package org.nbtaacp.companion;

import java.io.IOException;
import java.util.List;
import static org.nbtaacp.companion.CommandGuard.quote;

/** The loader skips a marked slot. A mark on this boot's running slot is normal during its trial. */
public final class Slots {
    public enum Health { EMPTY, READY, TESTING, PROVEN, BROKEN }
    public static final class Card {
        public final String version;
        public final Health health;
        final BuildSource source;

        Card(String version, BuildSource source, boolean main, boolean marked, boolean proven, boolean running) {
            this.version = version;
            this.source = source;
            if (!main) health = marked || !version.isEmpty() ? Health.BROKEN : Health.EMPTY;
            else if (marked) health = running ? Health.TESTING : Health.BROKEN;
            else if (proven) health = Health.PROVEN;
            else health = running ? Health.TESTING : Health.READY;
        }
    }

    public final String running, selected, target, usb, bootVersion;
    public final boolean androidAuto;
    public final Card a, b;

    Slots(Installer engine) throws IOException {
        running = field(read(engine, Installer.SLOT_INFO), "running");
        selected = Installer.selectedSlot(read(engine, Installer.SLOT_FILE));
        target = target(running, selected);
        a = card(engine, "a");
        b = card(engine, "b");
        // The version file may already describe a staged update to the same slot.
        String boot = engine.run("grep '^version ' '/fs/ram3/nbt-aa-boot.log' | tail -1", false).text();
        String[] fields = Installer.words(boot);
        bootVersion = fields.length == 3 && fields[2].equals("(slot-" + running + ")") ? fields[1] : "";
        String state = read(engine, "/fs/ram3/nbt-aa-state");
        androidAuto = "running".equals(field(state, "state")) && "android".equals(field(state, "kind"));
        usb = field(read(engine, "/fs/ram3/nbt-usblink.state"), "state");
    }

    static String target(String running, String selected) {
        return "a".equals(running) ? "b" : "b".equals(running) ? "a" : selected;
    }

    private static String field(String text, String key) {
        for (String row : text.split("\\R")) if (row.startsWith(key + "=")) return row.substring(key.length()+1);
        return "";
    }

    private static String read(Installer engine, String path) throws IOException {
        Exec.Result result = engine.run("cat " + quote(path), false);
        return result.code == 0 ? result.text().strip() : "";
    }

    private Card card(Installer engine, String name) throws IOException {
        String dir = Installer.RT_DIR + "/slot-" + name;
        List<String> names = engine.listing(dir);
        String version = read(engine, dir + "/version");
        BuildSource source = null;
        if (names.contains("source")) {
            try { source = BuildSource.parse(read(engine,dir + "/source"),version); }
            catch (IOException ignored) { /* Optional on older installs. */ }
        }
        return new Card(version, source, names.contains("libNbtAndroidAutoMain.so"),
                names.contains("unproven"), names.contains("proven"), name.equals(running));
    }
}
