package com.realchess3d.app;

import android.os.Build;
import android.os.Bundle;
import android.os.PowerManager;
import android.view.Display;
import android.view.WindowManager;
import android.webkit.WebView;

import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;

import com.getcapacitor.BridgeActivity;

public class MainActivity extends BridgeActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        registerPlugin(NearbyPlugin.class);   // Local multiplayer (Nearby Connections)
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON      // Don't let the screen sleep during a game
                | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);          // Draw the window on the GPU
        hideSystemBars();
        useHighestRefreshRate();
        keepSpeedSteady();
        keepRendererImportant();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();   // The bars come back after a swipe or a dialog: hide them again
    }

    /** Full-screen game: no status or navigation bar, they only slide in for a moment after a swipe from the edge. */
    private void hideSystemBars() {
        try {
            WindowInsetsControllerCompat c = WindowCompat.getInsetsController(getWindow(), getWindow().getDecorView());
            c.hide(WindowInsetsCompat.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        } catch (Exception ignored) { }
    }

    /** On 90 or 120 Hz screens, ask for the fastest mode at the current resolution so animation looks smooth. */
    @SuppressWarnings("deprecation")
    private void useHighestRefreshRate() {
        try {
            Display d = Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay();
            if (d == null) return;
            Display.Mode cur = d.getMode(), best = cur;
            for (Display.Mode m : d.getSupportedModes()) {
                if (m.getPhysicalWidth() == cur.getPhysicalWidth() && m.getPhysicalHeight() == cur.getPhysicalHeight()
                        && m.getRefreshRate() > best.getRefreshRate()) best = m;
            }
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.preferredDisplayModeId = best.getModeId();
            getWindow().setAttributes(lp);
        } catch (Exception ignored) { }
    }

    /** Phones that support it hold a steady speed instead of racing ahead and then slowing down when hot. */
    private void keepSpeedSteady() {
        try {
            PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
            if (pm != null && pm.isSustainedPerformanceModeSupported()) getWindow().setSustainedPerformanceMode(true);
        } catch (Exception ignored) { }
    }

    /** Tell Android the page's drawing process matters as much as the app, so it is not starved by other apps. */
    private void keepRendererImportant() {
        try {
            if (getBridge() != null && getBridge().getWebView() != null && Build.VERSION.SDK_INT >= 26)
                getBridge().getWebView().setRendererPriorityPolicy(WebView.RENDERER_PRIORITY_IMPORTANT, false);
        } catch (Exception ignored) { }
    }
}
