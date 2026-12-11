package gdsolver;

// The Android half of the loading screen (T295). Compiled to a dex (tools/gen_overlay_dex.ps1) that the mod embeds and loads with
// InMemoryDexClassLoader; src/mod/switch_overlay.hpp calls these static methods over JNI. Everything here runs on the Android UI thread,
// which is not the thread that builds the level, so the picture keeps turning while the game's own thread is busy.
import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

public final class SwitchOverlay {
    private static final String TAG = "gdsolver";
    private static final Handler UI = new Handler(Looper.getMainLooper());
    private static FrameLayout sRoot;
    private static TextView sText;
    private static String sBase = "";
    private static long sSince, sBeat;
    private static boolean sHold;
    private static final long MAX_MS = 60000, BEAT_MS = 120000;

    private static final Runnable TICK = new Runnable() {
        @Override public void run() {
            if (sRoot == null) return;
            long now = SystemClock.elapsedRealtime();
            if (sHold ? (now - sBeat > BEAT_MS) : (now - sSince > MAX_MS)) { Log.i(TAG, "switch overlay (view): closed by its own timer"); removeNow(); return; }
            sText.setText(sBase + " (" + ((now - sSince) / 1000) + " s)");
            UI.postDelayed(this, 250);
        }
    };

    private static void removeNow() {
        UI.removeCallbacks(TICK);
        FrameLayout r = sRoot;
        sRoot = null;
        sText = null;
        if (r != null && r.getParent() instanceof ViewGroup) ((ViewGroup) r.getParent()).removeView(r);
    }

    // Any thread. Puts the black view with the spinner over the game's content.
    public static void show(final Activity a, final String text, final boolean hold) {
        UI.post(new Runnable() {
            @Override public void run() {
                try {
                    if (sRoot != null) { sBase = text; sHold = hold; sBeat = SystemClock.elapsedRealtime(); return; }
                    FrameLayout root = new FrameLayout(a);
                    root.setBackgroundColor(Color.rgb(10, 8, 16));
                    root.setClickable(false);
                    root.setFocusable(false);
                    LinearLayout col = new LinearLayout(a);
                    col.setOrientation(LinearLayout.VERTICAL);
                    col.setGravity(Gravity.CENTER);
                    int minDim = Math.min(a.getResources().getDisplayMetrics().widthPixels, a.getResources().getDisplayMetrics().heightPixels);
                    ProgressBar pb = new ProgressBar(a);
                    pb.setIndeterminate(true);
                    pb.setIndeterminateTintList(ColorStateList.valueOf(Color.WHITE));
                    col.addView(pb, new LinearLayout.LayoutParams(minDim / 7, minDim / 7));
                    TextView tv = new TextView(a);
                    tv.setTextColor(Color.rgb(220, 220, 230));
                    tv.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, Math.max(28f, minDim / 22f));
                    tv.setGravity(Gravity.CENTER);
                    tv.setPadding(0, minDim / 14, 0, 0);
                    col.addView(tv, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
                    root.addView(col, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.CENTER));
                    sRoot = root;
                    sText = tv;
                    sBase = text;
                    sHold = hold;
                    sSince = SystemClock.elapsedRealtime();
                    sBeat = sSince;
                    tv.setText(text + " (0 s)");
                    a.addContentView(root, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
                    UI.postDelayed(TICK, 250);
                    Log.i(TAG, "switch overlay (view): created");
                } catch (Throwable t) {
                    Log.e(TAG, "switch overlay (view): failed", t);
                    sRoot = null;
                }
            }
        });
    }

    // The words (without the seconds) and a sign of life; called by the game's thread while a section search holds the view.
    public static void update(final String text) {
        UI.post(new Runnable() {
            @Override public void run() {
                sBase = text;
                sBeat = SystemClock.elapsedRealtime();
            }
        });
    }

    public static void hide() {
        UI.post(new Runnable() {
            @Override public void run() {
                if (sRoot != null) Log.i(TAG, "switch overlay (view): removed");
                removeNow();
            }
        });
    }
}
