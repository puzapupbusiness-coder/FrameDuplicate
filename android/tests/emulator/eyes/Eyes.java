package fdtest;

import android.accessibilityservice.AccessibilityServiceInfo;
import android.app.Instrumentation;
import android.app.UiAutomation;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityWindowInfo;

import org.json.JSONArray;

/** am instrument -w -r app.fdtest.eyes/fdtest.Eyes: everything with a text on the screen, topmost window first */
public final class Eyes extends Instrumentation {
    private final JSONArray found = new JSONArray();

    @Override
    public void onCreate(Bundle args) {
        super.onCreate(args);
        start();
    }

    @Override
    public void onStart() {
        final Bundle out = new Bundle();
        try {
            final UiAutomation ui = getUiAutomation(UiAutomation.FLAG_DONT_SUPPRESS_ACCESSIBILITY_SERVICES);
            final AccessibilityServiceInfo info = ui.getServiceInfo();
            info.flags |= AccessibilityServiceInfo.FLAG_RETRIEVE_INTERACTIVE_WINDOWS;
            ui.setServiceInfo(info);
            for (int i = 0; i < 20 && ui.getWindows().isEmpty(); ++i) Thread.sleep(100);
            for (AccessibilityWindowInfo w : ui.getWindows()) walk(w.getRoot());
            out.putString("screen", found.toString());
        } catch (Exception e) {
            out.putString("trouble", e.toString());
        }
        finish(0, out);
    }

    private void walk(AccessibilityNodeInfo n) {
        if (n == null || !n.isVisibleToUser()) return;
        if (n.getText() != null || n.getContentDescription() != null) {
            final Rect r = new Rect();
            n.getBoundsInScreen(r);
            found.put(new JSONArray().put(n.getText() == null ? "" : n.getText().toString()).put(n.getContentDescription() == null ? "" : n.getContentDescription().toString())
                    .put(n.isEnabled()).put(r.left).put(r.top).put(r.right).put(r.bottom));
        }
        for (int i = 0; i < n.getChildCount(); ++i) walk(n.getChild(i));
    }
}
