package org.nbtaacp.companion;

import android.app.Activity;
import android.content.*;
import android.content.pm.PackageInstaller;
import android.os.*;
import java.nio.file.*;
import java.util.concurrent.*;
import java.util.function.Consumer;
import org.json.JSONObject;

/** Main-thread state survives activity/service recreation while Android asks for confirmation. */
final class AppUpdates {
    private static AppUpdates instance;
    static AppUpdates get(Context context) {
        if (instance==null) instance = new AppUpdates(context.getApplicationContext());
        return instance;
    }

    private final Context context;
    private final SharedPreferences prefs;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private Consumer<JSONObject> view;
    private Activity foreground;
    private Intent confirmation;
    private Releases.Release offer;
    private JSONObject state;
    private int session;
    private boolean busy;

    private AppUpdates(Context context) {
        this.context = context;
        prefs = context.getSharedPreferences("appUpdates",Context.MODE_PRIVATE);
        session = prefs.getInt("session",-1);
        if (session!=-1 && installer().getSessionInfo(session)!=null) {
            busy = true;
            show("confirm",0);
        } else session = -1;
    }

    private PackageInstaller installer() { return context.getPackageManager().getPackageInstaller(); }
    boolean busy() { return busy; }
    String source() { return prefs.getString("repo",AppUpdate.SOURCE); }
    boolean automatic() { return prefs.getBoolean("auto",true); }
    void automatic(boolean enabled) { prefs.edit().putBoolean("auto",enabled).apply(); }

    void attach(Consumer<JSONObject> callback) {
        view = callback;
        if (view!=null && state!=null) view.accept(state);
    }

    private void show(String status, long percent) {
        state = CompanionService.object("type","appUpdate","status",status,"percent",percent,
                "version",offer==null ? "" : offer.version,"busy",busy);
        if (view!=null) view.accept(state);
    }

    void check(String repo, boolean manual) {
        if (busy) return;
        if (!Releases.valid(repo)) { show("source",0); return; }
        long now = System.currentTimeMillis();
        boolean cached = !manual && prefs.getLong("next",0)>now;
        if (!manual && (!automatic() || (state!=null && cached))) return;
        prefs.edit().putString("repo",repo).apply();
        if (!cached) prefs.edit().putLong("next",now+4*3600000L).apply();
        busy = true;
        offer = null;
        show("checking",0);
        worker.execute(() -> {
            JSONObject cache = cache();
            Releases client = new Releases(cache);
            try {
                Releases.Release item = cached ? client.cachedApp(repo) : client.checkApp(repo,true);
                boolean newer = item!=null && AppUpdate.compare(item.version,AppInstaller.installed(context).versionName)>0;
                main.post(() -> {
                    busy = false;
                    offer = newer ? item : null;
                    show(newer ? "available" : item==null ? (cached ? "idle" : "missing") : "current",0);
                });
            } catch (Exception e) {
                failure(client,"check");
            } finally { save(cache); }
        });
    }

    private JSONObject cache() {
        try { return new JSONObject(prefs.getString("cache","{}")); }
        catch (Exception e) { return new JSONObject(); }
    }
    private void save(JSONObject cache) { prefs.edit().putString("cache",cache.toString()).apply(); }
    private void failure(Releases client, String reason) {
        main.post(() -> {
            busy = false;
            show(client.waitUntil()>System.currentTimeMillis() ? "limit" : reason,0);
        });
    }

    void update(String version) {
        if (busy || offer==null || !offer.version.equals(version)) return;
        if (!context.getPackageManager().canRequestPackageInstalls()) { show("permission",0); return; }
        busy = true;
        show("download",0);
        worker.execute(() -> {
            JSONObject cache = cache();
            Releases client = new Releases(cache);
            try {
                Path apk = client.downloadApp(offer,context.getCacheDir().toPath(),
                        (count,total) -> main.post(() -> show("download",count*100/total)));
                try {
                    int id = AppInstaller.stage(context,apk);
                    main.post(() -> commit(id));
                } finally { apk.toFile().delete(); }
            } catch (Exception e) {
                String reason = String.valueOf(e.getMessage());
                failure(client,java.util.Set.of("package","signature","versionCode","checksum").contains(reason)
                        ? reason : "failed");
            } finally { save(cache); }
        });
    }

    private void commit(int id) {
        session = id;
        prefs.edit().putInt("session",id).apply();
        show("confirm",0);
        try { AppInstaller.commit(context,id); }
        catch (Exception e) { cancel(); }
    }

    void result(int id, int status, Intent prompt) {
        if (id<0 || id!=session) return;
        if (status==PackageInstaller.STATUS_PENDING_USER_ACTION && prompt!=null) {
            confirmation = prompt;
            foreground(foreground);
        } else finish(status==PackageInstaller.STATUS_SUCCESS ? "current" :
                status==PackageInstaller.STATUS_FAILURE_ABORTED ? "cancelled" : "failed");
    }

    void foreground(Activity activity) {
        foreground = activity;
        if (activity!=null && confirmation!=null) {
            Intent prompt = confirmation;
            confirmation = null;
            try { activity.startActivity(prompt); }
            catch (RuntimeException e) { cancel(); }
        }
    }

    void cancel() {
        if (session<0) return;
        try { installer().abandonSession(session); } catch (RuntimeException ignored) {}
        finish("cancelled");
    }

    private void finish(String status) {
        prefs.edit().remove("session").apply();
        session = -1;
        confirmation = null;
        busy = false;
        show(status,0);
    }
}
