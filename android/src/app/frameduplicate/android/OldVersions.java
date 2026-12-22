package app.frameduplicate.android;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;

import java.util.List;

/**
 * An update replaces the app, so normally no old version stays behind. Two can only be there when an earlier one was
 * published under another id.
 */
final class OldVersions {
    static boolean ours(String id, String own) {
        return !id.equals(own) && (id.startsWith("app.frameduplicate") || id.startsWith("app.frameboost"));
    }

    /** The app to remove, or null */
    static ResolveInfo find(Context c) {
        final Intent apps = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        final List<ResolveInfo> all = c.getPackageManager().queryIntentActivities(apps, PackageManager.ResolveInfoFlags.of(0));
        for (ResolveInfo r : all) if (ours(r.activityInfo.packageName, c.getPackageName())) return r;
        return null;
    }

    private OldVersions() {
    }
}
