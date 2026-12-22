package app.frameduplicate.android;

import android.Manifest;
import android.app.Activity;
import android.app.DownloadManager;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.media.projection.MediaProjectionConfig;
import android.media.projection.MediaProjectionManager;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.CompoundButton;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import java.util.Arrays;

/** The screen of the app, two pages. It is built again whenever something changes: there is not much of it. */
public final class MainActivity extends Activity implements CaptureService.Watcher {
    private static final int CAPTURE = 1;
    private static final int BLUE = 0xFF0A84FF, INDIGO = 0xFF5E5CE6, RED = 0xFFFF453A, CRIMSON = 0xFFD9264F, GREEN = 0xFF30D158;
    private static final int WHITE = 0xFFFFFFFF, SOFT = 0x99FFFFFF, FAINT = 0x66FFFFFF, CARD = 0x14FFFFFF, LINE = 0x1FFFFFFF;
    private static final int[] MULTIPLIERS = {1, 2, 3, 4, 6, 0};
    // Sharpening, vibrance, contrast, brighter dark areas
    private static final int[][] PRESETS = {{0, 0, 0, 0}, {60, 0, 0, 0}, {40, 45, 20, 0}, {30, 0, 0, 60}};
    private static final Text[] PRESET_NAMES = {Text.PRESET_OFF, Text.PRESET_SHARP, Text.PRESET_VIVID, Text.PRESET_DARK};
    private static final Text[] PRESET_SUBS = {Text.PRESET_OFF_SUB, Text.PRESET_SHARP_SUB, Text.PRESET_VIVID_SUB, Text.PRESET_DARK_SUB};
    private static final Text[] SLIDERS = {Text.SHARPENING, Text.VIBRANCE, Text.CONTRAST, Text.SHADOWS};

    private Prefs prefs;
    private Updater updater;
    private boolean tr;
    private LinearLayout page;
    private TextView gameNumber, shownNumber, asideText;
    private boolean drawnRunning;
    private boolean onPicture;          // the second page
    private boolean dragging;           // a slider is held: do not build the page again under the finger

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        prefs = new Prefs(this);
        onPicture = saved != null && saved.getBoolean("onPicture");
        updater = Updater.get(this);
        final ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{0xFF1A1838, 0xFF0D0F18, 0xFF0B1A2E}));
        final FrameLayout middle = new FrameLayout(this);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        // On tablets and in landscape a readable column in the middle
        final int width = Math.min(getResources().getDisplayMetrics().widthPixels, dp(560));
        middle.addView(page, new FrameLayout.LayoutParams(width, -2, Gravity.CENTER_HORIZONTAL));
        scroll.addView(middle, new ScrollView.LayoutParams(-1, -2));
        scroll.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets w) {
                final android.graphics.Insets i = w.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(i.left, i.top, i.right, i.bottom);
                return WindowInsets.CONSUMED;
            }
        });
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(Color.TRANSPARENT);
        getWindow().setNavigationBarColor(Color.TRANSPARENT);
        setContentView(scroll);
        updater.check(false);
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        final ViewGroup.LayoutParams p = page.getLayoutParams();
        p.width = Math.min(getResources().getDisplayMetrics().widthPixels, dp(560));
        page.setLayoutParams(p);
    }

    @Override
    protected void onSaveInstanceState(Bundle to) {
        super.onSaveInstanceState(to);
        to.putBoolean("onPicture", onPicture);
    }

    @Override
    protected void onResume() {
        super.onResume();
        final Runnable again = new Runnable() {
            @Override
            public void run() {
                build();
            }
        };
        CaptureService.watcher = this;
        OverlayService.changed = again;
        updater.listen(again);
        build();
    }

    @Override
    protected void onPause() {
        super.onPause();
        CaptureService.watcher = null;
        OverlayService.changed = null;
        updater.listen(null);
    }

    // ---------------------------------------------------------------- starting and stopping

    private void startOrStop() {
        final CaptureService s = CaptureService.running;
        if (s != null) {
            s.end(null, "");
            return;
        }
        CaptureService.problem = null;
        if (OverlayService.instance == null) return;
        final MediaProjectionManager m = getSystemService(MediaProjectionManager.class);
        startActivityForResult(m.createScreenCaptureIntent(MediaProjectionConfig.createConfigForUserChoice()), CAPTURE);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != CAPTURE || result != RESULT_OK || data == null) return;
        startForegroundService(new Intent(this, CaptureService.class).setAction(CaptureService.START)
                .putExtra(CaptureService.CODE, result).putExtra(CaptureService.DATA, data));
    }

    @Override
    public void onSession() {
        final CaptureService s = CaptureService.running;
        if (onPicture && s != null && drawnRunning) return;         // no numbers on that page
        if (s == null != !drawnRunning || s == null || gameNumber == null) {
            build();
            return;
        }
        numbers(s);
    }

    private void numbers(CaptureService s) {
        gameNumber.setText(String.valueOf(Math.round(s.gameFps)));
        shownNumber.setText(String.valueOf(Math.round(s.shownFps)));
        asideText.setVisibility(s.aside ? View.VISIBLE : View.GONE);
    }

    private void open(Intent i) {
        try {
            startActivity(i);
        } catch (ActivityNotFoundException e) {
            Variant.log("no screen for " + i);
        }
    }

    // ---------------------------------------------------------------- the page

    private String say(Text t) {
        return t.in(tr);
    }

    private void build() {
        if (dragging) return;
        tr = prefs.turkish();
        final CaptureService s = CaptureService.running;
        drawnRunning = s != null;
        gameNumber = null;
        page.removeAllViews();
        page.setPadding(dp(20), dp(20), dp(20), dp(24));

        head();
        tabs();
        if (onPicture) {
            presets();
            sliders();
            startButton(s);
            page.addView(space(text(say(Text.PICTURE_LIVE), 13, SOFT, false), 10, 4));
            return;
        }
        if (s != null) {
            running(s);
        } else {
            update();
            if (CaptureService.problem != null) {
                final LinearLayout c = card(page, 0x33FF453A);
                c.addView(text(say(CaptureService.problem) + CaptureService.problemDetail, 14, WHITE, false));
            }
            permissions();
        }
        multiplier();
        startButton(s);
        if (s == null) {
            page.addView(space(text(say(OverlayService.instance != null ? Text.START_HINT : Text.NEEDS_OVERLAY), 13, SOFT, false), 10, 4));
        }
        switches();
        if (s == null) old();
        foot();
    }

    private void startButton(CaptureService s) {
        button(page, say(s != null ? Text.STOP : Text.START), s != null ? RED : BLUE, s != null ? CRIMSON : INDIGO, 54,
                s != null || OverlayService.instance != null, new View.OnClickListener() {
                    @Override
                    public void onClick(View v) {
                        startOrStop();
                    }
                });
    }

    private void tabs() {
        final LinearLayout bar = segments();
        for (int i = 0; i < 2; ++i) {
            final boolean picture = i == 1;
            segment(bar, say(picture ? Text.TAB_PICTURE : Text.TITLE), onPicture == picture, 1, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    onPicture = picture;
                    build();
                    ((ScrollView) page.getParent().getParent()).scrollTo(0, 0);
                }
            });
        }
        page.addView(space(bar, 0, 16));
    }

    private LinearLayout segments() {
        final LinearLayout bar = row();
        bar.setBackground(round(0x33000000, 24, LINE));
        bar.setPadding(dp(3), dp(3), dp(3), dp(3));
        return bar;
    }

    private void segment(LinearLayout bar, String label, boolean on, float weight, View.OnClickListener l) {
        final TextView t = text(label, 14, on ? WHITE : SOFT, true);
        t.setGravity(Gravity.CENTER);
        t.setSingleLine();
        t.setSelected(on);
        if (on) t.setBackground(round(0x59FFFFFF, 21, 0x66FFFFFF));
        t.setOnClickListener(l);
        bar.addView(t, new LinearLayout.LayoutParams(0, dp(42), weight));
    }

    // ---------------------------------------------------------------- the second page

    private void presets() {
        final int[] now = prefs.picture();
        int chosen = -1;
        for (int i = 0; i < PRESETS.length; ++i) if (Arrays.equals(PRESETS[i], now)) chosen = i;
        page.addView(space(text(say(Text.PRESETS) + (chosen < 0 ? "  ·  " + say(Text.CUSTOM) : ""), 12, SOFT, true), 0, 8));
        LinearLayout row = null;
        for (int i = 0; i < PRESETS.length; ++i) {
            if (i % 2 == 0) page.addView(space(row = row(), 0, 10));
            final int[] values = PRESETS[i];
            final boolean on = i == chosen;
            final LinearLayout c = new LinearLayout(this);
            c.setOrientation(LinearLayout.VERTICAL);
            c.setPadding(dp(16), dp(16), dp(12), dp(16));
            c.setMinimumHeight(dp(92));
            c.setSelected(on);
            c.setBackground(ripple(round(on ? 0x590A84FF : CARD, 20, on ? 0xFF409CFF : LINE)));
            c.addView(text(say(PRESET_NAMES[i]), 18, WHITE, true));
            c.addView(space(text(say(PRESET_SUBS[i]), 13, SOFT, false), 4, 0));
            c.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    prefs.setPicture(values);
                    apply();
                    build();
                }
            });
            final LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, -1, 1);
            if (i % 2 == 1) p.leftMargin = dp(10);
            row.addView(c, p);
        }
    }

    private void sliders() {
        page.addView(space(text(say(Text.ADJUST), 12, SOFT, true), 8, 8));
        final LinearLayout c = card(page, CARD);
        final int[] now = prefs.picture();
        for (int i = 0; i < SLIDERS.length; ++i) {
            final int which = i;
            final LinearLayout row = row();
            row.addView(text(say(SLIDERS[i]), 15, WHITE, false), new LinearLayout.LayoutParams(0, -2, 1));
            final TextView number = text(percent(now[i]), 15, SOFT, true);
            row.addView(number);
            c.addView(space(row, i == 0 ? 0 : 10, 0));
            final SeekBar bar = new SeekBar(this);
            bar.setMax(100);
            bar.setProgress(now[i]);
            bar.setContentDescription(say(SLIDERS[i]));
            bar.setProgressTintList(ColorStateList.valueOf(BLUE));
            bar.setThumbTintList(ColorStateList.valueOf(WHITE));
            bar.setPadding(dp(12), dp(10), dp(12), dp(10));
            bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                @Override
                public void onProgressChanged(SeekBar b, int value, boolean user) {
                    if (!user) return;
                    final int[] v = prefs.picture();
                    v[which] = value;
                    prefs.setPicture(v);
                    number.setText(percent(value));
                    apply();
                }

                @Override
                public void onStartTrackingTouch(SeekBar b) {
                    dragging = true;
                }

                @Override
                public void onStopTrackingTouch(SeekBar b) {
                    dragging = false;
                    build();
                }
            });
            c.addView(bar);
        }
    }

    private String percent(int v) {
        return tr ? "%" + v : v + "%";
    }

    // ---------------------------------------------------------------- the first page

    private void head() {
        final LinearLayout row = row();
        final TextView title = text(say(onPicture ? Text.PICTURE : Text.TITLE), 26, WHITE, true);
        row.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        final TextView language = text(tr ? "TR" : "EN", 13, WHITE, true);
        language.setGravity(Gravity.CENTER);
        language.setBackground(round(CARD, 18, LINE));
        language.setPadding(dp(16), dp(8), dp(16), dp(8));
        language.setContentDescription(tr ? "Dil: Türkçe. English için dokun" : "Language: English. Tap for Türkçe");
        language.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                prefs.setTurkish(!tr);
                build();
            }
        });
        row.addView(language);
        page.addView(row);
        page.addView(space(text(say(onPicture ? Text.PICTURE_SUB : Text.SUB), 14, SOFT, false), 2, 14));
    }

    private void running(CaptureService s) {
        final LinearLayout c = card(page, CARD);
        final TextView state = text("●  " + say(Text.RUNNING), 13, GREEN, true);
        c.addView(space(state, 0, 6));
        final LinearLayout row = row();
        gameNumber = text("0", 44, SOFT, true);
        shownNumber = text("0", 44, 0xFF64D2FF, true);
        row.addView(column(gameNumber, say(Text.GAME)));
        final TextView arrow = text("→", 28, SOFT, false);
        arrow.setPadding(dp(20), 0, dp(20), dp(14));
        row.addView(arrow);
        row.addView(column(shownNumber, say(Text.SCREEN)));
        c.addView(row);
        asideText = text(say(Text.ASIDE), 13, SOFT, false);
        c.addView(asideText);
        numbers(s);
    }

    private View column(TextView number, String under) {
        final LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.addView(number);
        l.addView(text(under, 13, SOFT, false));
        return l;
    }

    private void permissions() {
        final boolean overlay = OverlayService.enabled(this);
        final boolean notes = checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED;
        if (overlay && notes) return;
        page.addView(space(text(say(Text.PERMISSIONS), 12, SOFT, true), 6, 8));
        final LinearLayout c = card(page, CARD);
        step(c, overlay, say(Text.OVERLAY), say(Text.OVERLAY_SUB), new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                open(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS));
            }
        });
        if (!overlay) {
            c.addView(space(text(say(Text.RESTRICTED), 13, SOFT, false), 10, 2));
            c.addView(link(say(Text.APP_INFO), new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    open(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
                }
            }));
        }
        final View line = new View(this);
        line.setBackgroundColor(LINE);
        final LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, Math.max(1, dp(1)));
        p.setMargins(0, dp(12), 0, dp(12));
        c.addView(line, p);
        step(c, notes, say(Text.NOTIFICATIONS), say(Text.NOTIFICATIONS_SUB), new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 2);
            }
        });
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] names, int[] results) {
        // Refused twice: Android no longer asks, only the settings can change it
        if (request == 2 && results.length == 1 && results[0] != PackageManager.PERMISSION_GRANTED
                && !shouldShowRequestPermissionRationale(names[0])) {
            open(new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE, getPackageName()));
        }
        build();
    }

    private void step(LinearLayout to, boolean done, String title, String sub, View.OnClickListener action) {
        final LinearLayout row = row();
        final LinearLayout words = new LinearLayout(this);
        words.setOrientation(LinearLayout.VERTICAL);
        words.addView(text(title, 15, WHITE, true));
        if (!done) words.addView(space(text(sub, 13, SOFT, false), 2, 0));
        row.addView(words, new LinearLayout.LayoutParams(0, -2, 1));
        if (done) {
            final TextView tick = text("✓", 20, GREEN, true);
            tick.setPadding(dp(12), 0, dp(6), 0);
            row.addView(tick);
        } else {
            final TextView b = text(say(Text.ALLOW), 14, WHITE, true);
            b.setGravity(Gravity.CENTER);
            b.setPadding(dp(16), dp(10), dp(16), dp(10));
            b.setBackground(ripple(round(BLUE, 20, 0)));
            b.setOnClickListener(action);
            final LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
            p.leftMargin = dp(12);
            row.addView(b, p);
        }
        to.addView(row);
    }

    private void multiplier() {
        page.addView(space(text(say(Text.MULTIPLIER), 12, SOFT, true), 6, 8));
        final LinearLayout bar = segments();
        for (final int m : MULTIPLIERS) {
            final String label = m == 0 ? say(Text.AUTO) : m == 1 ? say(Text.MULTIPLIER_OFF) : m + "x";
            segment(bar, label, prefs.multiplier() == m, m == 0 ? 1.9f : m == 1 ? 1.5f : 1, new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    prefs.setMultiplier(m);
                    apply();
                    build();
                }
            });
        }
        page.addView(bar);
        final int hz = Math.round(fastest());
        final boolean auto = prefs.multiplier() == 0;
        final String hint = prefs.multiplier() == 1 ? say(Text.OFF_HINT) : String.format(say(auto ? Text.AUTO_HINT : Text.FIXED_HINT), auto && prefs.halfRate() ? hz / 2 : hz);
        page.addView(space(text(hint, 13, SOFT, false), 8, 14));
    }

    private float fastest() {
        float best = 0;
        for (Display.Mode m : getDisplay().getSupportedModes()) best = Math.max(best, m.getRefreshRate());
        return best;
    }

    private void apply() {
        if (CaptureService.running != null) CaptureService.running.applySettings();
    }

    private void switches() {
        final LinearLayout c = card(page, CARD);
        toggle(c, say(Text.HALF), say(Text.HALF_SUB), prefs.halfRate(), new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton b, boolean on) {
                prefs.setHalfRate(on);
                apply();
                build();
            }
        });
        toggle(c, say(Text.FPS), null, prefs.showFps(), new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton b, boolean on) {
                prefs.setShowFps(on);
                apply();
            }
        });
    }

    private void toggle(LinearLayout to, String title, String sub, boolean on, CompoundButton.OnCheckedChangeListener l) {
        final LinearLayout row = row();
        row.setMinimumHeight(dp(48));
        final LinearLayout words = new LinearLayout(this);
        words.setOrientation(LinearLayout.VERTICAL);
        words.addView(text(title, 15, WHITE, false));
        if (sub != null) words.addView(text(sub, 13, SOFT, false));
        row.addView(words, new LinearLayout.LayoutParams(0, -2, 1));
        final Switch s = new Switch(this);
        s.setChecked(on);
        s.setContentDescription(title);
        s.setTrackTintList(new ColorStateList(new int[][]{{android.R.attr.state_checked}, {}}, new int[]{GREEN, 0x66FFFFFF}));
        s.setThumbTintList(ColorStateList.valueOf(WHITE));
        s.setOnCheckedChangeListener(l);
        row.addView(s);
        to.addView(row);
    }

    private void update() {
        final Updater.Step st = updater.state();
        if (st == Updater.Step.FAILED) {
            final LinearLayout c = card(page, 0x33FF9F0A);
            c.addView(text(say(Text.UPDATE_FAILED), 14, WHITE, false));
            c.addView(link(say(Text.WEBSITE), new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    open(new Intent(Intent.ACTION_VIEW, Uri.parse(Release.PAGE)));
                }
            }));
            return;
        }
        if (updater.release() == null || st != Updater.Step.AVAILABLE && st != Updater.Step.LOADING && st != Updater.Step.CONFIRM) return;
        final LinearLayout c = card(page, 0x330A84FF);
        c.addView(text(String.format(say(Text.UPDATE_TITLE), updater.release().version), 16, WHITE, true));
        c.addView(space(text(say(Text.UPDATE_BODY), 13, SOFT, false), 4, 10));
        final String label = st == Updater.Step.LOADING ? String.format(say(Text.UPDATE_LOADING), updater.percent())
                : say(st == Updater.Step.CONFIRM ? Text.UPDATE_CONFIRM : Text.UPDATE_NOW);
        button(c, label, BLUE, INDIGO, 44, st == Updater.Step.AVAILABLE, new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                updater.install();
            }
        });
    }

    private void old() {
        page.addView(space(text(say(Text.OLD_TITLE).toUpperCase(new java.util.Locale(tr ? "tr" : "en")), 12, SOFT, true), 14, 8));
        final LinearLayout c = card(page, CARD);
        final ResolveInfo found = OldVersions.find(this);
        if (found == null) {
            c.addView(text(say(Text.OLD_NONE), 13, SOFT, false));
            c.addView(link(say(Text.OLD_DOWNLOADS), new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    open(new Intent(DownloadManager.ACTION_VIEW_DOWNLOADS));
                }
            }));
            return;
        }
        c.addView(space(text(String.format(say(Text.OLD_FOUND), found.loadLabel(getPackageManager())), 14, WHITE, false), 0, 10));
        button(c, say(Text.OLD_REMOVE), RED, CRIMSON, 44, true, new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                open(new Intent(Intent.ACTION_DELETE, Uri.parse("package:" + found.activityInfo.packageName)));
            }
        });
    }

    private void foot() {
        final Updater.Step st = updater.state();
        final LinearLayout row = row();
        row.setGravity(Gravity.CENTER);
        row.addView(text("FrameDuplicate " + Updater.version(this) + "  ·  ", 13, FAINT, false));
        final String label = say(st == Updater.Step.CHECKING ? Text.CHECKING : st == Updater.Step.CURRENT ? Text.CURRENT : Text.CHECK);
        final TextView check = link(label, new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                updater.check(true);
            }
        });
        check.setTextSize(13);
        row.addView(check);
        page.addView(space(row, 6, 0));
    }

    // ---------------------------------------------------------------- pieces

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private TextView text(String s, int size, int color, boolean bold) {
        final TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.create(Typeface.DEFAULT, 600, false));
        return t;
    }

    private TextView link(String s, View.OnClickListener l) {
        final TextView t = text(s, 14, 0xFF409CFF, true);
        t.setPadding(0, dp(10), 0, dp(10));
        t.setOnClickListener(l);
        return t;
    }

    private LinearLayout row() {
        final LinearLayout l = new LinearLayout(this);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    private LinearLayout card(LinearLayout to, int color) {
        final LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setBackground(round(color, 20, LINE));
        l.setPadding(dp(16), dp(14), dp(16), dp(14));
        to.addView(space(l, 0, 14));
        return l;
    }

    private <T extends View> T space(T v, int above, int below) {
        final LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(above);
        p.bottomMargin = dp(below);
        v.setLayoutParams(p);
        return v;
    }

    private void button(LinearLayout to, String label, int from, int until, int height, boolean on, View.OnClickListener l) {
        final TextView t = text(label, 16, WHITE, true);
        t.setGravity(Gravity.CENTER);
        final GradientDrawable g = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{from, until});
        g.setCornerRadius(dp(height / 2f));
        t.setBackground(ripple(g));
        t.setEnabled(on);
        t.setAlpha(on ? 1 : 0.4f);
        t.setOnClickListener(l);
        final LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, dp(height));
        to.addView(t, p);
    }

    private GradientDrawable round(int color, int radius, int line) {
        final GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(radius));
        if (line != 0) g.setStroke(Math.max(1, dp(0.7f)), line);
        return g;
    }

    private static RippleDrawable ripple(GradientDrawable g) {
        return new RippleDrawable(ColorStateList.valueOf(0x40FFFFFF), g, null);
    }
}
