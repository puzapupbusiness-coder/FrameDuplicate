package app.frameduplicate.android;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Handler;
import android.os.Looper;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

/** Looks for a new version, downloads and checks it, hands it to Android's installer. Lives as long as the app. */
final class Updater {
    enum Step { IDLE, CHECKING, CURRENT, AVAILABLE, LOADING, CONFIRM, FAILED }

    private static Updater only;

    private final Context app;
    private final Handler main = new Handler(Looper.getMainLooper());
    private Step state = Step.IDLE;
    private Release release;
    private int percent;
    private Runnable listener;

    /** Main thread only, like everything here that is not private */
    static Updater get(Context c) {
        if (only == null) only = new Updater(c.getApplicationContext());
        return only;
    }

    private Updater(Context app) {
        this.app = app;
        tidy(app);
    }

    static String version(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            return "0";
        }
    }

    /** Deletes update files that were downloaded earlier */
    static void tidy(Context c) {
        final File[] old = folder(c).listFiles();
        if (old != null) for (File f : old) f.delete();
    }

    private static File folder(Context c) {
        final File d = new File(c.getCacheDir(), "update");
        d.mkdirs();
        return d;
    }

    Step state() {
        return state;
    }

    Release release() {
        return release;
    }

    int percent() {
        return percent;
    }

    void listen(Runnable r) {
        listener = r;
    }

    private void set(Step s) {
        state = s;
        Variant.log("update state " + s);
        if (listener != null) listener.run();
    }

    private void post(final Step s) {
        main.post(new Runnable() {
            @Override
            public void run() {
                set(s);
            }
        });
    }

    /** `manual`: the user asked, so say it when there is nothing new or the network is missing */
    void check(final boolean manual) {
        if (state == Step.CHECKING || state == Step.LOADING || state == Step.CONFIRM) return;
        final Step before = state;
        set(Step.CHECKING);
        new Thread("update-check") {
            @Override
            public void run() {
                try {
                    final Release r = Release.find(Variant.API, version(app), !Variant.TEST);
                    main.post(new Runnable() {
                        @Override
                        public void run() {
                            release = r;
                            set(r != null ? Step.AVAILABLE : manual ? Step.CURRENT : Step.IDLE);
                        }
                    });
                } catch (IOException | RuntimeException e) {
                    Variant.log("update check: " + e);
                    post(manual ? Step.FAILED : before == Step.AVAILABLE ? before : Step.IDLE);
                }
            }
        }.start();
    }

    void install() {
        final Release r = release;
        if (r == null || state == Step.LOADING || state == Step.CONFIRM) return;
        percent = 0;
        set(Step.LOADING);
        new Thread("update-download") {
            @Override
            public void run() {
                final File file = new File(folder(app), Release.FILE);
                try {
                    r.download(file, new Release.Progress() {
                        @Override
                        public void at(final int p) {
                            if (p == percent) return;
                            percent = p;
                            post(Step.LOADING);
                        }
                    });
                    verify(file, r.version);
                    hand(file);
                    post(Step.CONFIRM);
                } catch (IOException | RuntimeException e) {
                    Variant.log("update: " + e);
                    post(Step.FAILED);
                } finally {
                    file.delete();      // the installer has its own copy
                }
            }
        }.start();
    }

    /** Our app, the promised version, newer than this one, signed with the same key */
    private void verify(File file, String version) throws IOException {
        final PackageManager pm = app.getPackageManager();
        final PackageInfo fresh = pm.getPackageArchiveInfo(file.getPath(), PackageManager.GET_SIGNING_CERTIFICATES);
        final PackageInfo own;
        try {
            own = pm.getPackageInfo(app.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES);
        } catch (PackageManager.NameNotFoundException e) {
            throw new IOException(e);
        }
        if (fresh == null || !app.getPackageName().equals(fresh.packageName) || !version.equals(fresh.versionName)
                || fresh.getLongVersionCode() <= own.getLongVersionCode()) {
            throw new IOException("The download is not the expected version.");
        }
        final Set<Signature> a = signers(fresh), b = signers(own);
        if (a.isEmpty() || !a.equals(b)) throw new IOException("The download is not signed by FrameDuplicate.");
    }

    private static Set<Signature> signers(PackageInfo p) {
        final Set<Signature> s = new HashSet<>();
        if (p.signingInfo != null) {
            final Signature[] all = p.signingInfo.getApkContentsSigners();
            if (all != null) s.addAll(Arrays.asList(all));
        }
        return s;
    }

    private void hand(File file) throws IOException {
        final PackageInstaller installer = app.getPackageManager().getPackageInstaller();
        for (PackageInstaller.SessionInfo old : installer.getMySessions()) {
            try {
                installer.abandonSession(old.getSessionId());
            } catch (RuntimeException e) {
                Variant.log("old session: " + e);
            }
        }
        final PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        p.setAppPackageName(app.getPackageName());
        p.setSize(file.length());
        final int id = installer.createSession(p);
        try (PackageInstaller.Session s = installer.openSession(id)) {
            try (InputStream in = new FileInputStream(file); OutputStream out = s.openWrite("app", 0, file.length())) {
                final byte[] b = new byte[65536];
                for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
                s.fsync(out);
            }
            // The system adds its answer to this message, so it has to be changeable
            s.commit(PendingIntent.getBroadcast(app, id, new Intent(app, InstallReceiver.class).setAction(InstallReceiver.INSTALL),
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE).getIntentSender());
        }
    }

    /** From InstallReceiver. Success is never seen: the app is replaced and closed then. */
    void answered(int status) {
        set(status == PackageInstaller.STATUS_FAILURE_ABORTED && release != null ? Step.AVAILABLE : Step.FAILED);
    }
}
