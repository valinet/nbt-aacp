package org.nbtaacp.companion;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.database.Cursor;
import android.net.*;
import android.os.*;
import android.provider.OpenableColumns;
import org.json.JSONObject;
import org.json.JSONArray;
import java.nio.charset.StandardCharsets;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;
import javax.net.SocketFactory;

/** Owns the SSH session and staged release across activity recreation. One writer at a time. */
public final class CompanionService extends Service implements CompanionApi.PinStore {
    final class LocalBinder extends Binder {
        CompanionService service() { return CompanionService.this; }
    }
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private volatile CompanionApi api;
    private SharedPreferences prefs;
    private Consumer<String> view;
    private final ExecutorService checks = Executors.newSingleThreadExecutor();
    private volatile Releases.Release available;
    private final JSONObject cache = new JSONObject();
    private Releases releases;
    private volatile JSONObject matches = new JSONObject();
    private JSONArray sources = new JSONArray();
    private final Map<String, Releases.Release> choices = new LinkedHashMap<>();
    private AppUpdates updates;
    private Uri archive;
    private BuildSource downloadSource;
    private CompanionApi.Inspection release;
    private String latest;
    private boolean writing;
    private PowerManager.WakeLock wake;
    private int files;
    private long bytes;
    private boolean committed;
    private volatile boolean cancelRequested;

    @Override public IBinder onBind(Intent intent) { return new LocalBinder(); }
    @Override public void onCreate() {
        super.onCreate();
        prefs = getSharedPreferences("connection", MODE_PRIVATE);
        try {
            JSONObject saved = new JSONObject(prefs.getString("cache","{}"));
            for (Iterator<String> i=saved.keys(); i.hasNext();) {
                String name = i.next();
                cache.put(name,saved.get(name));
            }
        } catch (org.json.JSONException ignored) {}
        try (InputStream in = getAssets().open("sources.json")) {
            sources = new JSONArray(new String(in.readAllBytes(), StandardCharsets.UTF_8));
        } catch (IOException | org.json.JSONException ignored) {} // Custom remains available.
        releases = new Releases(cache);
        try { matches = releases.matches(sources); } catch (org.json.JSONException ignored) {}
        updates = AppUpdates.get(this);
    }

    // One head unit, including when moving from its network address to USB.
    @Override public String load(String ignored) { return prefs.getString("pin", null); }
    @Override public synchronized String pinIfAbsent(String id, String value) throws IOException {
        if (load(id) == null && !prefs.edit().putString("pin", value).commit())
            throw new IOException("Cannot save the host key.");
        return load(id);
    }

    void attach(Consumer<String> callback) {
        view = callback;
        updates.attach(callback==null ? null : this::send);
        if (callback == null) return;
        config();
        if (writing) { if (latest != null) callback.accept(latest); }
        else {
            request("refresh", "", null);
            request("check", "auto", null);
            updates.check(updates.source(),false);
        }
    }

    static JSONObject object(Object... pairs) {
        JSONObject json = new JSONObject();
        try {
            for (int i=0; i<pairs.length; i+=2) json.put((String)pairs[i], pairs[i+1]);
        } catch (org.json.JSONException e) { throw new IllegalArgumentException(e); }
        return json;
    }

    private void send(JSONObject message) {
        String data = message.toString();
        main.post(() -> {
            if (message.optString("type").equals("progress")) latest = data;
            if (view != null) view.accept(data);
        });
    }

    private void config() {
        send(object("type","config","sources",sources,"matches",matches,"appRepo",updates.source(),"appAuto",updates.automatic(),"repo",prefs.getString("repo", Releases.DEFAULT),
                "preview",prefs.getBoolean("preview",false),"address",prefs.getString("address", CompanionApi.DEFAULT_HOST),
                "pin",load(""),"custom",prefs.contains("secret"),"expected",prefs.getString("expected",""),
                "version",prefs.getString("version","")));
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        String channel = "install";
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel(channel, "AACP Companion", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE);
        boolean german = intent != null && intent.getBooleanExtra("de", false);
        Notification notification = new Notification.Builder(this, channel)
                .setSmallIcon(android.R.drawable.stat_notify_sync).setContentTitle("AACP Companion")
                .setContentText(german ? "Update läuft · Verbindung halten" : "Updating · Stay connected")
                .setContentIntent(open).setOngoing(true).build();
        startForeground(1, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        if (!writing && updates.busy()) {
            send(object("type","appBusy"));
            stopForeground(STOP_FOREGROUND_REMOVE);
            stopSelf();
            return START_NOT_STICKY;
        }
        if (!writing && intent != null) {
            writing = true;
            cancelRequested = false;
            wake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "AACP:install");
            wake.acquire(30 * 60 * 1000L);
            request(intent.getAction(), intent.getStringExtra("value"), null);
        }
        return START_NOT_STICKY;
    }

    private void check(String action, String value) {
        synchronized (cache) {
            try {
                choices.clear();
                if ("versions".equals(action)) {
                    String repo = prefs.getString("repo", Releases.DEFAULT);
                    JSONArray rows = new JSONArray();
                    for (Releases.Release item : releases.list(repo,prefs.getBoolean("preview",false))) {
                        String id = UUID.randomUUID().toString();
                        choices.put(id,item);
                        rows.put(object("id",id,"version",item.version,"date",item.date,
                                "preview",item.preview,"size",item.size));
                    }
                    matches = releases.matches(sources);
                    send(object("type","versions","rows",rows,"matches",matches));
                    return;
                }
                if ("source".equals(action)) {
                    JSONObject options = new JSONObject(value);
                    String repo = options.getString("repo").trim();
                    if (!Releases.valid(repo)) throw new IOException("Invalid release source.");
                    prefs.edit().putString("repo",repo).putBoolean("preview",options.getBoolean("preview")).apply();
                    config();
                }
                available = releases.check(prefs.getString("repo", Releases.DEFAULT),
                        prefs.getBoolean("preview",false),!"auto".equals(value));
                matches = releases.matches(sources);
                send(object("type","available","version",available.version,"notes",available.notes,
                        "size",available.size,"matches",matches));
            } catch (Exception e) {
                if ("versions".equals(action)) {
                    send(object("type","versions","error",true,"until",releases.waitUntil()));
                    return;
                }
                available = null;
                send(object("type","unavailable","detail",e.toString(),"until",releases.waitUntil()));
            } finally { prefs.edit().putString("cache",cache.toString()).apply(); }
        }
    }

    void request(String action, String value, Uri uri) {
        if (action.startsWith("app")) {
            if (writing) return;
            switch (action) {
                case "appCheck": updates.check(value.trim(),true); config(); break;
                case "appAuto": updates.automatic(Boolean.parseBoolean(value)); config(); break;
                case "appInstall": updates.update(value); break;
                case "appCancel": updates.cancel(); break;
            }
            return;
        }
        if ("check".equals(action) || "source".equals(action) || "versions".equals(action)) {
            checks.execute(() -> check(action,value));
            return;
        }
        if ("cancel".equals(action)) {
            cancelRequested = true;
            if (api != null) api.cancel();
            return;
        }
        boolean job = "install".equals(action) || "uninstall".equals(action);
        if (writing && !job) return;
        worker.execute(() -> {
            try {
                if (api == null) api = new CompanionApi(getCacheDir().toPath().resolve("releases"), this);
                execute(action, value, uri);
            } catch (Exception error) {
                String detail = error.toString();
                String code = detail.contains("host key changed") ? "changed" :
                        detail.contains("Login failed") ? "login" :
                        "Cancelled.".equals(error.getMessage()) ? "cancelled" : action;
                if ("download".equals(action) && releases.waitUntil()>System.currentTimeMillis())
                    send(object("type","unavailable","detail",detail,"until",releases.waitUntil()));
                if (!Set.of("download","zip","sums").contains(action) && api != null) {
                    try { api.disconnect(null); } catch (IOException ignored) {}
                }
                send(object("type","error","action",action,"code",code,"detail",detail,"commit",committed,
                        "portBusy",api != null && api.usbState() == CompanionApi.UsbState.PORT_BUSY));
            } finally {
                if (job) main.post(() -> {
                    writing = false;
                    if (wake.isHeld()) wake.release();
                    latest = null;
                    stopForeground(STOP_FOREGROUND_REMOVE);
                    stopSelf();
                });
            }
        });
    }

    @SuppressWarnings("deprecation")
    private void connect(boolean networkOnly) throws Exception {
        ConnectivityManager manager = getSystemService(ConnectivityManager.class);
        Map<String,SocketFactory> routes = new LinkedHashMap<>();
        for (Network network : manager.getAllNetworks()) {
            NetworkCapabilities caps = manager.getNetworkCapabilities(network);
            if (caps == null) continue;
            if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) routes.put("Ethernet", network.getSocketFactory());
            if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) routes.put("Wi-Fi", network.getSocketFactory());
        }
        if (routes.isEmpty()) routes.put("Network", SocketFactory.getDefault());
        char[] password = Credentials.read(prefs);
        String address = prefs.getString("address", CompanionApi.DEFAULT_HOST);
        LinkedHashSet<String> hosts = new LinkedHashSet<>(List.of(prefs.getString("last", address), address, CompanionApi.DEFAULT_HOST));
        try {
            for (String host : hosts) {
                try {
                    if (api.connect(host, 22, password, (h,p,key) -> true, networkOnly, routes, null)
                            == CompanionApi.Transport.NETWORK) prefs.edit().putString("last", host).apply();
                    return;
                } catch (IOException e) {
                    if (e instanceof InstallException || host.equals(CompanionApi.DEFAULT_HOST)) throw e;
                }
            }
        } finally { Arrays.fill(password, '\0'); }
    }

    private JSONObject card(Slots.Card slot) {
        BuildSource source = slot.source;
        return object("version",slot.version,"health",slot.health.name(),
                "name",source==null ? null : source.name,"repo",source==null ? null : source.repo);
    }

    private void status() throws Exception {
        Slots slots = api.slots();
        config();
        send(object("type","status","route",api.route,"aa",slots.androidAuto,"usb",slots.usb,
                "running",slots.running,"bootVersion",slots.bootVersion,"selected",slots.selected,"target",slots.target,
                "a",card(slots.a),"b",card(slots.b)));
    }

    private InputStream open(Uri uri) throws IOException {
        if (uri == null || !"content".equals(uri.getScheme()) || Logs.URI.getAuthority().equals(uri.getAuthority()))
            throw new IOException("Choose a local document.");
        InputStream stream = getContentResolver().openInputStream(uri);
        if (stream == null) throw new IOException("Document unavailable.");
        return stream;
    }

    private void inspect(Uri sums) throws IOException {
        release = null;
        String name = null;
        downloadSource = null;
        try (Cursor c = getContentResolver().query(archive, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) name = c.getString(0);
        } catch (RuntimeException ignored) { /* Some providers omit the display name. */ }
        try (InputStream data = open(archive); InputStream check = sums == null ? null : open(sums)) {
            release = api.inspectZip(data, name, check, null);
        }
        send(object("type","zip","version",release.version,"files",release.fileCount,"bytes",release.bytes,"checked",sums!=null));
    }

    private void progress(String step) {
        if (cancelRequested && !committed && !step.equals("commit")) api.cancel();
        if (step.startsWith("verified ")) {
            files++;
            bytes += Long.parseLong(step.substring(9));
            step = committed ? "loader" : "files";
        } else if (!Set.of("check","mark","commit","loader","finish").contains(step)) return;
        if (step.equals("commit")) committed = true;
        send(object("type","progress","step",step,"count",files,"bytes",bytes,"total",release.fileCount,
                "size",release.bytes,"commit",committed));
    }

    private void execute(String action, String value, Uri uri) throws Exception {
        committed = false;
        switch (action) {
            case "download":
                synchronized (cache) {
                    release = null;
                    try {
                        Releases.Release item = choices.get(value);
                        if (item == null && available != null && available.version.equals(value)) item = available;
                        if (item == null) throw new IOException("Check again.");
                        downloadSource = BuildSource.download(prefs.getString("repo",Releases.DEFAULT),sources);
                        release = releases.download(item,api,(count,total) ->
                                send(object("type","downloading","count",count,"total",total)));
                        send(object("type","zip","version",release.version,"files",release.fileCount,
                                "bytes",release.bytes,"checked",true));
                    } finally { prefs.edit().putString("cache",cache.toString()).apply(); }
                }
                return;
            case "zip": archive = uri; inspect(null); return;
            case "sums": inspect(uri); return;
            case "password": Credentials.save(prefs, value); break;
            case "forget": prefs.edit().remove("pin").remove("expected").remove("version").commit(); break;
            case "address":
                String host = value.strip().isEmpty() ? CompanionApi.DEFAULT_HOST : value.strip();
                if (!host.matches("[A-Za-z0-9_.:%-]{1,253}")) throw new IOException("Invalid host.");
                prefs.edit().putString("address", host).remove("last").apply();
                break;
            case "refresh":
                if (api.route == null) connect(false);
                status(); return;
            case "connect": connect(false); status(); return;
            case "network": connect(true); status(); return;
            case "install":
                if (release == null) throw new IOException("Select the release again.");
                files = 0;
                bytes = 0;
                progress("check");
                JSONObject confirmation = new JSONObject(value);
                if (!release.version.equals(confirmation.getString("version")))
                    throw new IOException("Release changed. Review again.");
                value = confirmation.getString("target");
                CompanionApi.Slot slot = CompanionApi.Slot.valueOf(value.toUpperCase(Locale.ROOT));
                if (slot == CompanionApi.Slot.AUTO) throw new IOException("Confirm the destination first.");
                api.install(slot, false, false, this::progress, confirmation.getString("running"),downloadSource);
                prefs.edit().putString("expected", value).putString("version",release.version).commit();
                send(object("type","done","target",value,"version",release.version));
                return;
            case "confirmed": prefs.edit().remove("expected").remove("version").apply(); return;
            case "restart":
                boolean manual = api.reboot(false, null) == CompanionApi.RebootResult.MANUAL_RESTART;
                api.disconnect(null);
                send(object("type","restart","manual",manual)); return;
            case "switch": api.select(CompanionApi.Slot.valueOf(value.toUpperCase(Locale.ROOT))); break;
            case "logs": api.fetchLogs(Logs.file(this).toPath(), null); break;
            case "repair": api.setupUsbLink(true, null); break;
            case "disable": api.disableUsbLink(true, null); break;
            case "uninstall":
                api.uninstall(false, null);
                prefs.edit().remove("expected").remove("version").apply();
                break;
            default: return;
        }
        if (Set.of("address","forget","password").contains(action)) {
            api.disconnect(null);
            config();
        }
        send(object("type","complete","action",action));
    }

    @Override public void onDestroy() {
        if (wake != null && wake.isHeld()) wake.release();
        if (api != null) api.close();
        worker.shutdownNow();
        checks.shutdownNow();
        super.onDestroy();
    }
}
