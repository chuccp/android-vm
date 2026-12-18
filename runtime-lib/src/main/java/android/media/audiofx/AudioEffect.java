package android.media.audiofx;

/**
 * Guest 侧 android.media.audiofx.AudioEffect（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AudioEffect {

    public static final java.lang.String ACTION_CLOSE_AUDIO_EFFECT_CONTROL_SESSION = "android.media.action.CLOSE_AUDIO_EFFECT_CONTROL_SESSION";
    public static final java.lang.String ACTION_DISPLAY_AUDIO_EFFECT_CONTROL_PANEL = "android.media.action.DISPLAY_AUDIO_EFFECT_CONTROL_PANEL";
    public static final java.lang.String ACTION_OPEN_AUDIO_EFFECT_CONTROL_SESSION = "android.media.action.OPEN_AUDIO_EFFECT_CONTROL_SESSION";
    public static final int ALREADY_EXISTS = -2;
    public static final int CONTENT_TYPE_GAME = 2;
    public static final int CONTENT_TYPE_MOVIE = 1;
    public static final int CONTENT_TYPE_MUSIC = 0;
    public static final int CONTENT_TYPE_VOICE = 3;
    public static final java.lang.String EFFECT_AUXILIARY = "Auxiliary";
    public static final java.lang.String EFFECT_INSERT = "Insert";
    public static final java.lang.String EFFECT_POST_PROCESSING = "Post Processing";
    public static final java.lang.String EFFECT_PRE_PROCESSING = "Pre Processing";
    public static final java.util.UUID EFFECT_TYPE_AEC = null;
    public static final java.util.UUID EFFECT_TYPE_AGC = null;
    public static final java.util.UUID EFFECT_TYPE_BASS_BOOST = null;
    public static final java.util.UUID EFFECT_TYPE_DYNAMICS_PROCESSING = null;
    public static final java.util.UUID EFFECT_TYPE_ENV_REVERB = null;
    public static final java.util.UUID EFFECT_TYPE_EQUALIZER = null;
    public static final java.util.UUID EFFECT_TYPE_HAPTIC_GENERATOR = null;
    public static final java.util.UUID EFFECT_TYPE_LOUDNESS_ENHANCER = null;
    public static final java.util.UUID EFFECT_TYPE_NS = null;
    public static final java.util.UUID EFFECT_TYPE_PRESET_REVERB = null;
    public static final java.util.UUID EFFECT_TYPE_VIRTUALIZER = null;
    public static final int ERROR = -1;
    public static final int ERROR_BAD_VALUE = -4;
    public static final int ERROR_DEAD_OBJECT = -7;
    public static final int ERROR_INVALID_OPERATION = -5;
    public static final int ERROR_NO_INIT = -3;
    public static final int ERROR_NO_MEMORY = -6;
    public static final java.lang.String EXTRA_AUDIO_SESSION = "android.media.extra.AUDIO_SESSION";
    public static final java.lang.String EXTRA_CONTENT_TYPE = "android.media.extra.CONTENT_TYPE";
    public static final java.lang.String EXTRA_PACKAGE_NAME = "android.media.extra.PACKAGE_NAME";
    public static final int SUCCESS = 0;

    public AudioEffect() {
    }

    public void release() {
    }

    public void finalize() {
    }

    public android.media.audiofx.AudioEffect.Descriptor getDescriptor() {
        return null;
    }

    public static android.media.audiofx.AudioEffect.Descriptor[] queryEffects() {
        return null;
    }

    public int setEnabled(boolean a0) {
        return 0;
    }

    public int getId() {
        return 0;
    }

    public boolean getEnabled() {
        return false;
    }

    public boolean hasControl() {
        return false;
    }

    public void setEnableStatusListener(android.media.audiofx.AudioEffect.OnEnableStatusChangeListener a0) {
    }

    public void setControlStatusListener(android.media.audiofx.AudioEffect.OnControlStatusChangeListener a0) {
    }

    public class Descriptor {

        public java.lang.String connectMode = null;
        public java.lang.String implementor = null;
        public java.lang.String name = null;
        public java.util.UUID type = null;
        public java.util.UUID uuid = null;

        public Descriptor() {
        }

        public Descriptor(java.lang.String a0, java.lang.String a1, java.lang.String a2, java.lang.String a3, java.lang.String a4) {
        }

        public int hashCode() {
            return 0;
        }

        public boolean equals(java.lang.Object a0) {
            return false;
        }
    }

    public interface OnControlStatusChangeListener {

        default void onControlStatusChange(android.media.audiofx.AudioEffect a0, boolean a1) {
        }
    }

    public interface OnEnableStatusChangeListener {

        default void onEnableStatusChange(android.media.audiofx.AudioEffect a0, boolean a1) {
        }
    }
}
