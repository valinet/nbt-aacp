package org.nbtaacp.companion;

import android.app.Activity;
import android.content.*;
import android.graphics.Color;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.webkit.*;
import java.io.*;
import java.util.Set;

public final class MainActivity extends Activity {
    private static final String ORIGIN = "https://companion.invalid/";
    private WebView web;
    private CompanionService service;
    private boolean ready, german;
    private Uri pending;
    private final ServiceConnection connection = new ServiceConnection() {
        public void onServiceConnected(ComponentName name, IBinder binder) {
            service = ((CompanionService.LocalBinder)binder).service();
            attach();
        }
        public void onServiceDisconnected(ComponentName name) { service = null; }
    };

    private void attach() {
        if (service == null || !ready) return;
        service.attach(json -> web.evaluateJavascript("window.receive(" + json + ")", null));
        openPending();
    }

    private void openPending() {
        if (service != null && ready && pending != null) {
            service.request("zip","",pending);
            pending = null;
        }
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (Intent.ACTION_VIEW.equals(intent.getAction())) {
            pending = intent.getData();
            openPending();
        }
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (saved == null && Intent.ACTION_VIEW.equals(getIntent().getAction())) pending = getIntent().getData();
        web = new WebView(this);
        web.setBackgroundColor(Color.rgb(12,17,27));
        android.widget.FrameLayout frame = new android.widget.FrameLayout(this);
        frame.addView(web);
        frame.setOnApplyWindowInsetsListener((v,insets) -> {
            android.graphics.Insets e = insets.getInsets(WindowInsets.Type.systemBars() |
                    WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
            v.setPadding(e.left,e.top,e.right,e.bottom);
            return WindowInsets.CONSUMED;
        });
        setContentView(frame);
        WebSettings settings = web.getSettings();
        settings.setAllowContentAccess(false);
        settings.setAllowFileAccess(false);
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        web.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) { return true; }
            @Override public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                String url = request.getUrl().toString();
                if (url.startsWith(ORIGIN)) {
                    String file = url.substring(ORIGIN.length());
                    if (file.matches("index[.]html|app[.]js|versions[.]js|style[.]css")) {
                        String mime = file.endsWith("js") ? "application/javascript" :
                                file.endsWith("css") ? "text/css" : "text/html";
                        try { return new WebResourceResponse(mime, "UTF-8", getAssets().open(file)); }
                        catch (IOException ignored) {}
                    }
                }
                return new WebResourceResponse("text/plain","UTF-8",null);
            }
        });
        web.addJavascriptInterface(new Bridge(), "Phone");
        web.loadUrl(ORIGIN + "index.html");
        bindService(new Intent(this, CompanionService.class), connection, BIND_AUTO_CREATE);
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(0, () ->
                web.evaluateJavascript("window.goBack && window.goBack()", result -> {
                    if (!"true".equals(result)) finish();
                }));
    }

    private final class Bridge {
        @JavascriptInterface public void send(String action, String value) {
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                switch (action) {
                    case "ready": ready = true; attach(); break;
                    case "language": german = "de".equals(value); break;
                    case "theme":
                        boolean light = "light".equals(value);
                        int flags = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS |
                                WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                        getWindow().getInsetsController().setSystemBarsAppearance(light ? flags : 0, flags);
                        web.setBackgroundColor(Color.parseColor(light ? "#F2F5FA" : "#0C111B"));
                        break;
                    case "pick":
                        boolean zip = "zip".equals(value);
                        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                                .setType(zip ? "application/zip" : "text/plain");
                        startActivityForResult(picker, zip ? 1 : 2);
                        break;
                    case "share":
                        Intent share = new Intent(Intent.ACTION_SEND).setType("application/zip")
                                .putExtra(Intent.EXTRA_STREAM, Logs.URI)
                                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                        share.setClipData(ClipData.newRawUri("AACP", Logs.URI));
                        startActivity(Intent.createChooser(share, null));
                        break;
                    case "copy":
                        getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("AACP", value));
                        break;
                    case "appPermission":
                        Intent settings = new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                Uri.parse("package:"+getPackageName()));
                        try { startActivity(settings); }
                        catch (ActivityNotFoundException e) { startActivity(new Intent(android.provider.Settings.ACTION_SETTINGS)); }
                        break;
                    case "haptic": web.performHapticFeedback(HapticFeedbackConstants.CONFIRM); break;
                    case "install": case "uninstall": case "switch": case "restore":
                        startForegroundService(new Intent(MainActivity.this, CompanionService.class)
                                .setAction(action).putExtra("value",value).putExtra("de",german));
                        break;
                    default:
                        if (service != null && Set.of("appCheck","appAuto","appInstall","appCancel","check","source","versions","download","connect","refresh","network","address","password","forget",
                                "cancel","confirmed","restart","history","snapshots","logs","repair","disable").contains(action))
                            service.request(action,value,null);
                }
            });
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (result == RESULT_OK && data != null && service != null)
            service.request(request == 1 ? "zip" : "sums","",data.getData());
        else web.evaluateJavascript("window.receive({type:'dismiss'})",null);
    }

    @Override protected void onResume() {
        super.onResume();
        AppUpdates.get(this).foreground(this);
    }

    @Override protected void onPause() {
        AppUpdates.get(this).foreground(null);
        super.onPause();
    }

    @Override protected void onDestroy() {
        if (service != null) service.attach(null);
        unbindService(connection);
        web.destroy();
        super.onDestroy();
    }
}
