package app.frameduplicate.android;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Test build only: am broadcast -n app.frameduplicate.android/.TestDoor --es api URL --ez check true --ei multiplier 2 */
public final class TestDoor extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent i) {
        if (i.hasExtra("api")) Variant.API = i.getStringExtra("api");
        if (i.hasExtra("multiplier")) new Prefs(c).setMultiplier(i.getIntExtra("multiplier", 2));
        if (i.getBooleanExtra("check", false)) Updater.get(c).check(true);
        if (i.getBooleanExtra("install", false)) Updater.get(c).install();
        Variant.log("door done");
    }
}
