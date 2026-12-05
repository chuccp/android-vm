package android.view;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

/** Reports display rotation changes on the main looper. */
public abstract class OrientationEventListener {
    public static final int ORIENTATION_UNKNOWN = -1;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final WindowManager windowManager;
    private final int rate;
    private boolean enabled;
    private int lastOrientation = ORIENTATION_UNKNOWN;

    private final Runnable sample = new Runnable() {
        @Override
        public void run() {
            if (!enabled) return;
            int rotation = windowManager == null ? 0
                    : windowManager.getDefaultDisplay().getRotation();
            int orientation = rotationToDegrees(rotation);
            if (orientation != lastOrientation) {
                lastOrientation = orientation;
                onOrientationChanged(orientation);
            }
            handler.postDelayed(this, Math.max(100, rate));
        }
    };

    public OrientationEventListener(Context context) {
        this(context, 3);
    }

    public OrientationEventListener(Context context, int rate) {
        this.rate = rate;
        WindowManager wm = context == null ? null
                : (WindowManager) context.getSystemService(Context.WINDOW_SERVICE);
        windowManager = wm;
    }

    public boolean canDetectOrientation() {
        return windowManager != null;
    }

    public void enable() {
        if (enabled || !canDetectOrientation()) return;
        enabled = true;
        handler.post(sample);
    }

    public void disable() {
        enabled = false;
        handler.removeCallbacks(sample);
    }

    public abstract void onOrientationChanged(int orientation);

    private static int rotationToDegrees(int rotation) {
        switch (rotation) {
            case 1: return 90;
            case 2: return 180;
            case 3: return 270;
            default: return 0;
        }
    }
}
