package app.frameduplicate.android;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Test build only: am broadcast -n app.frameduplicate.android/.TestDoor --es api URL --ez check true --ei multiplier 2 --es picture 60,0,0,0 */
public final class TestDoor extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent i) {
        if (i.hasExtra("api")) Variant.API = i.getStringExtra("api");
        if (i.hasExtra("multiplier")) new Prefs(c).setMultiplier(i.getIntExtra("multiplier", 2));
        if (i.hasExtra("picture")) {
            final String[] v = i.getStringExtra("picture").split(",");
            new Prefs(c).setPicture(new int[] {Integer.parseInt(v[0]), Integer.parseInt(v[1]), Integer.parseInt(v[2]), Integer.parseInt(v[3])});
        }
        if (CaptureService.running != null) CaptureService.running.applySettings();
        if (i.getBooleanExtra("check", false)) Updater.get(c).check(true);
        if (i.getBooleanExtra("install", false)) Updater.get(c).install();
        Variant.log("door done");
    }
}
