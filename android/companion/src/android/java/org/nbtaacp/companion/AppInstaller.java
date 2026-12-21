package org.nbtaacp.companion;

import android.app.PendingIntent;
import android.content.*;
import android.content.pm.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;

/** Only Android's session callback can supply the confirmation intent. */
public final class AppInstaller extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        AppUpdates.get(context).result(intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID,-1),
                intent.getIntExtra(PackageInstaller.EXTRA_STATUS,PackageInstaller.STATUS_FAILURE),
                intent.getParcelableExtra(Intent.EXTRA_INTENT,Intent.class));
    }

    private static final PackageManager.PackageInfoFlags FLAGS =
            PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES);

    private static AppUpdate.Package info(PackageInfo pkg) {
        if (pkg==null) return null;
        return new AppUpdate.Package() {
            public String name() { return pkg.packageName; }
            public long code() { return pkg.getLongVersionCode(); }
            public Set<String> signers() {
                Set<String> result = new HashSet<>();
                if (pkg.signingInfo!=null)
                    for (Signature cert : pkg.signingInfo.getApkContentsSigners()) result.add(cert.toCharsString());
                return result;
            }
        };
    }

    static PackageInfo installed(Context context) throws Exception {
        return context.getPackageManager().getPackageInfo(context.getPackageName(),FLAGS);
    }

    static int stage(Context context, Path apk) throws Exception {
        PackageManager pm = context.getPackageManager();
        AppUpdate.verify(info(installed(context)),info(pm.getPackageArchiveInfo(apk.toString(),FLAGS)));
        PackageInstaller installer = pm.getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(context.getPackageName());
        params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED);
        int id = installer.createSession(params);
        try (PackageInstaller.Session session = installer.openSession(id);
             InputStream in = Files.newInputStream(apk);
             OutputStream out = session.openWrite("base.apk",0,Files.size(apk))) {
            in.transferTo(out);
            session.fsync(out);
            return id;
        } catch (Exception e) {
            installer.abandonSession(id);
            throw e;
        }
    }

    static void commit(Context context, int id) throws IOException {
        Intent result = new Intent(context,AppInstaller.class);
        PendingIntent callback = PendingIntent.getBroadcast(context,id,result,PendingIntent.FLAG_MUTABLE);
        try (PackageInstaller.Session session = context.getPackageManager().getPackageInstaller().openSession(id)) {
            session.commit(callback.getIntentSender());
        }
    }
}
