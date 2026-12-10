package android.content;

import android.view.WindowManager;
import android.media.AudioManager;

/** Narrow access to host platform services. */
public final class VmHostServices {
    private VmHostServices() {
    }

    public static native WindowManager getWindowManager();

    public static native AudioManager getAudioManager();
}
