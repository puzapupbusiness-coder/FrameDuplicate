package app.frameduplicate.android;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;

/** Answers of Android's installer, and the first moment after an update */
public final class InstallReceiver extends BroadcastReceiver {
    static final String INSTALL = "app.frameduplicate.android.INSTALL";

    @Override
    public void onReceive(Context c, Intent intent) {
        if (Intent.ACTION_MY_PACKAGE_REPLACED.equals(intent.getAction())) {
            Updater.tidy(c);
            updated(c);
            return;
        }
        if (!INSTALL.equals(intent.getAction())) return;
        final int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        Variant.log("installer: " + status + " " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            final Intent ask = intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class);
            if (ask != null) c.startActivity(ask.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } else if (status != PackageInstaller.STATUS_SUCCESS) {
            Updater.get(c).answered(status);
        }
    }

    /** Android closes the app to replace it and does not let it open itself again: offer that in a notification */
    private static void updated(Context c) {
        final boolean tr = new Prefs(c).turkish();
        final NotificationManager m = c.getSystemService(NotificationManager.class);
        m.createNotificationChannel(new NotificationChannel("updates", Text.UPDATE_CHANNEL.in(tr), NotificationManager.IMPORTANCE_DEFAULT));
        m.notify(2, new Notification.Builder(c, "updates")
                .setSmallIcon(R.drawable.status)
                .setContentTitle("FrameDuplicate")
                .setContentText(String.format(Text.UPDATED.in(tr), Updater.version(c)))
                .setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(c, 0, new Intent(c, MainActivity.class), PendingIntent.FLAG_IMMUTABLE))
                .build());
    }
}
