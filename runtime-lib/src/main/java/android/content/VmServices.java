package android.content;

import android.view.WindowManager;
import android.media.AudioManager;

/** Narrow access to host platform services. */
public final class VmServices {
    private VmServices() {
    }

    public static native WindowManager getWindowManager();

    public static native AudioManager getAudioManager();
}
